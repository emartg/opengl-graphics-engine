/*
 * MaterialPreviewCacheTest.cpp
 * This file tests the Material_Preview_Cache class: what counts as a change of a material, which previews are drawn, and which
 * one gives its place to a new one; and the images of the studio of the previews in the engine's resources directory.
 */

#include <gtest/gtest.h>

#include "core/material/Material_Preview_Cache.h"
#include "core/shader/Shader.h"
#include "core/texture/Texture.h"

#include <stb_image.h>

#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
	// Returns a shader that is not compiled, which needs no OpenGL context
	std::shared_ptr<Shader> make_shader()
	{
		return std::make_shared<Shader>("Test Shader", "test.vert.glsl", "test.frag.glsl");
	}

	std::shared_ptr<Material> make_material(const std::shared_ptr<Shader>& shader, const Material_Parameters& parameters = {})
	{
		return std::make_shared<Material>("Test Material", shader, parameters);
	}

	// Returns a texture without an OpenGL texture, which has an identifier like any other
	std::shared_ptr<Texture> make_texture()
	{
		return std::make_shared<Texture>("Test Texture", 0u, Texture_Type::UNDEFINED);
	}

	// Returns the places of the previews that are drawn at the end of the frame
	std::vector<std::size_t> finish_frame(Material_Preview_Cache& cache)
	{
		std::vector<std::size_t> indices;
		for (const auto& preview : cache.finish_frame()) indices.push_back(preview.index);
		return indices;
	}

	const std::vector<std::size_t> NOTHING{};
} // namespace

TEST(MaterialPreviewCacheTest, TheStateFollowsWhatChangesTheImage)
{
	const auto material = make_material(make_shader(), { { "shininess", 32.0f } });
	const auto texture  = make_texture();
	auto       state    = Material_Preview_Cache::get_state(*material);
	const auto changes  = [&] {
		const auto new_state  = Material_Preview_Cache::get_state(*material);
		const bool is_changed = new_state != state;
		state                 = new_state;
		return is_changed;
	};
	EXPECT_FALSE(changes());

	material->set_parameter("shininess", 64.0f);
	EXPECT_TRUE(changes());
	material->set_parameter("shininess", 64.0f);
	EXPECT_FALSE(changes());
	material->set_parameter("shininess", true); // a value of another type counts as unset
	EXPECT_TRUE(changes());
	material->remove_parameter("shininess");
	EXPECT_TRUE(changes());
	material->set_texture("albedo_map", texture);
	EXPECT_TRUE(changes());
	material->set_texture("albedo_map", make_texture());
	EXPECT_TRUE(changes());
	material->remove_texture("albedo_map");
	EXPECT_TRUE(changes());
	material->set_environment(Environment_Mode::SKYBOX);
	EXPECT_TRUE(changes());
}

TEST(MaterialPreviewCacheTest, TheStateIgnoresWhatDoesNotChangeTheImage)
{
	const auto material = make_material(make_shader());
	material->set_environment(Environment_Mode::SKYBOX);
	const auto state = Material_Preview_Cache::get_state(*material);

	material->set_name("Another Name");
	material->set_file_path("another_file.material.json");
	material->set_environment(Environment_Mode::DYNAMIC, 256); // the previews have surroundings of their own
	material->set_is_override_allowed("color", false);
	material->set_texture("albedo_map", nullptr); // a slot without a texture is like no slot
	EXPECT_EQ(Material_Preview_Cache::get_state(*material), state);
}

TEST(MaterialPreviewCacheTest, TheStateHasOnlyTheOverridesThatTheMaterialAllows)
{
	const auto material = make_material(make_shader());
	material->set_is_override_allowed("shininess", false);
	const Material_Parameters overrides{ { "opacity", 0.5f }, { "shininess", 8.0f } };

	const auto state = Material_Preview_Cache::get_state(*material, overrides);
	EXPECT_EQ(state.overrides, (Material_Parameters{ { "opacity", 0.5f } }));
	EXPECT_NE(state, Material_Preview_Cache::get_state(*material));
	EXPECT_EQ(Material_Preview_Cache::get_state(*material, { { "shininess", 8.0f } }), Material_Preview_Cache::get_state(*material));
}

TEST(MaterialPreviewCacheTest, TheStateTellsTheShadersApartAndTheirReloads)
{
	EXPECT_NE(
		Material_Preview_Cache::get_state(*make_material(make_shader())),
		Material_Preview_Cache::get_state(*make_material(make_shader())));

	const auto state = Material_Preview_Cache::get_state(*make_material(make_shader()));
	EXPECT_EQ(state.shader_compile_count, 0u); // a shader that is not compiled
	auto reloaded_state = state;
	++reloaded_state.shader_compile_count;
	EXPECT_NE(reloaded_state, state);
}

TEST(MaterialPreviewCacheTest, DrawsAPreviewOnceUntilItsMaterialChanges)
{
	Material_Preview_Cache cache;
	const auto             material = make_material(make_shader());

	const auto index = cache.request(material);
	ASSERT_TRUE(index.has_value());
	EXPECT_EQ(cache.request(material), index); // asked for twice in a frame, drawn once
	EXPECT_EQ(finish_frame(cache), std::vector{ *index });

	EXPECT_EQ(cache.request(material), index);
	EXPECT_EQ(finish_frame(cache), NOTHING);

	material->set_parameter("shininess", 8.0f);
	EXPECT_EQ(cache.request(material), index); // in the same place
	EXPECT_EQ(finish_frame(cache), std::vector{ *index });
	EXPECT_EQ(cache.request(material), index);
	EXPECT_EQ(finish_frame(cache), NOTHING);
	EXPECT_EQ(cache.get_preview_count(), 1u);
}

TEST(MaterialPreviewCacheTest, AMaterialThatChangesAfterItIsAskedForIsDrawnAsItIs)
{
	Material_Preview_Cache cache;
	const auto             material = make_material(make_shader(), { { "shininess", 1.0f } });

	const auto index = cache.request(material);
	material->set_parameter("shininess", 2.0f);
	EXPECT_EQ(finish_frame(cache), std::vector{ *index });
	EXPECT_EQ(cache.request(material), index); // drawn with the last value already
	EXPECT_EQ(finish_frame(cache), NOTHING);

	material->set_parameter("shininess", 1.0f); // back to the value of the request, which was never drawn
	EXPECT_EQ(cache.request(material), index);
	EXPECT_EQ(finish_frame(cache), std::vector{ *index });
}

TEST(MaterialPreviewCacheTest, KeepsAPreviewForEachSetOfOverridesOfAFrame)
{
	Material_Preview_Cache    cache;
	const auto                material = make_material(make_shader());
	const Material_Parameters overrides{ { "opacity", 0.5f } };

	const auto plain      = cache.request(material);
	const auto overridden = cache.request(material, overrides);
	ASSERT_TRUE(plain && overridden);
	EXPECT_NE(plain, overridden);
	const auto previews = cache.finish_frame();
	ASSERT_EQ(previews.size(), 2u);
	EXPECT_TRUE(previews[*plain].overrides.empty());
	EXPECT_EQ(previews[*overridden].overrides, overrides);

	EXPECT_EQ(cache.request(material), plain);
	EXPECT_EQ(cache.request(material, overrides), overridden);
	EXPECT_EQ(finish_frame(cache), NOTHING);
}

TEST(MaterialPreviewCacheTest, AValueThatIsDraggedDoesNotFillTheCache)
{
	Material_Preview_Cache cache;
	const auto             material = make_material(make_shader());

	// a window shows the material as an object draws it, and another one, drawn after it, the material itself
	std::size_t drawn_count{ 0 };
	for (int frame = 0; frame < 200; ++frame)
	{
		EXPECT_TRUE(cache.request(material, { { "opacity", frame / 200.0f } }).has_value());
		EXPECT_TRUE(cache.request(material).has_value());
		drawn_count += cache.finish_frame().size();
	}
	EXPECT_EQ(cache.get_preview_count(), 2u);
	EXPECT_EQ(drawn_count, 201u); // the material itself was drawn once
}

TEST(MaterialPreviewCacheTest, TheOneThatNobodyHasAskedForTheLongestTimeGoesFirst)
{
	Material_Preview_Cache                 cache;
	const auto                             shader = make_shader();
	std::vector<std::shared_ptr<Material>> materials;
	for (std::size_t i = 0; i < Material_Preview_Cache::MAX_PREVIEWS; ++i)
	{
		materials.push_back(make_material(shader));
		EXPECT_EQ(cache.request(materials.back()), i);
	}
	EXPECT_EQ(cache.finish_frame().size(), Material_Preview_Cache::MAX_PREVIEWS);

	// all of them but the sixth are asked for again, so its place is the one that a new material takes
	for (std::size_t i = 0; i < materials.size(); ++i)
		if (i != 5)
			cache.request(materials[i]);
	EXPECT_EQ(finish_frame(cache), NOTHING);
	const auto new_material = make_material(shader);
	EXPECT_EQ(cache.request(new_material), 5u);
	EXPECT_EQ(finish_frame(cache), std::vector<std::size_t>{ 5 });
	// the next one is the first of the last frame in which they were asked for
	EXPECT_EQ(cache.request(materials[5]), 0u);
	EXPECT_EQ(cache.get_preview_count(), Material_Preview_Cache::MAX_PREVIEWS);
}

TEST(MaterialPreviewCacheTest, NoPlaceIsTakenThatWasAskedForInTheSameFrame)
{
	Material_Preview_Cache                 cache;
	const auto                             shader = make_shader();
	std::vector<std::shared_ptr<Material>> materials;
	for (std::size_t i = 0; i < Material_Preview_Cache::MAX_PREVIEWS; ++i)
	{
		materials.push_back(make_material(shader));
		cache.request(materials.back());
	}
	const auto one_more = make_material(shader);
	EXPECT_FALSE(cache.request(one_more).has_value());
	EXPECT_EQ(cache.request(materials.front()), 0u); // the others keep their places

	cache.finish_frame();
	EXPECT_TRUE(cache.request(one_more).has_value()); // in the next frame there is a place
}

TEST(MaterialPreviewCacheTest, NeedsAMaterialWithAShader)
{
	Material_Preview_Cache cache;
	EXPECT_FALSE(cache.request(nullptr).has_value());
	EXPECT_FALSE(cache.request(make_material(nullptr)).has_value());
	EXPECT_EQ(cache.get_preview_count(), 0u);
}

TEST(MaterialPreviewCacheTest, AMaterialThatIsRemovedIsNotKeptNorDrawn)
{
	Material_Preview_Cache cache;
	auto                   material = make_material(make_shader());
	cache.request(material);
	const std::weak_ptr<Material> removed{ material };
	material.reset();
	EXPECT_TRUE(removed.expired());
	EXPECT_EQ(finish_frame(cache), NOTHING);

	cache.clear();
	EXPECT_EQ(cache.get_preview_count(), 0u);
}

TEST(MaterialPreviewCacheTest, TheStudioHasItsSixImages)
{
	const fs::path              folder{ fs::path{ ENGINE_UNIT_TESTS_RESOURCES_DIR } / "studio" };
	const std::set<std::string> expected{ "posx.png", "negx.png", "posy.png", "negy.png", "posz.png", "negz.png" };
	std::set<std::string>       found; // with the case of their letters, which Windows ignores when it opens a file
	for (const auto& entry : fs::directory_iterator{ folder }) found.insert(entry.path().filename().string());
	EXPECT_EQ(found, expected);

	int first_width{ 0 };
	for (const std::string& name : expected)
	{
		int width{ 0 }, height{ 0 }, component_count{ 0 };
		ASSERT_NE(stbi_info((folder / name).string().c_str(), &width, &height, &component_count), 0) << name;
		first_width = first_width == 0 ? width : first_width;
		EXPECT_EQ(width, height) << name; // the faces of a cubemap are squares of the same size
		EXPECT_EQ(width, first_width) << name;
		EXPECT_EQ(component_count, 3) << name; // an image of one component would be drawn red
	}
}
