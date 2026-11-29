/*
 * AssetImportTest.cpp
 * This file tests the import of assets: the plans of the Asset_Importer class (the files that a model refers to, the
 * faces of a cubemap, and textures), with the engine's sample models and with models written by the tests, and the
 * copies of Asset_Registry (import_files and duplicate), which never overwrite and leave nothing behind when they fail.
 */

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "core/asset/Asset_Importer.h"
#include "core/asset/Asset_Registry.h"

namespace fs = std::filesystem;

namespace
{
	void write_file(const fs::path& file, const std::string& text = "data")
	{
		fs::create_directories(file.parent_path());
		std::ofstream stream{ file, std::ios::binary };
		stream << text;
	}

	std::string read_file(const fs::path& file)
	{
		std::ifstream     stream{ file, std::ios::binary };
		std::stringstream text;
		text << stream.rdbuf();
		return text.str();
	}

	// Returns the paths of the files of a plan inside the folder that receives them, as texts
	std::set<std::string> targets_of(const Import_Plan& plan)
	{
		std::set<std::string> targets;
		for (const Import_File& file : plan.files) targets.insert(file.target.generic_string());
		return targets;
	}

	// An .obj of one triangle whose material has the given texture
	void write_obj(const fs::path& obj, const std::string& texture)
	{
		fs::path mtl = obj;
		mtl.replace_extension(".mtl");
		write_file(obj, "mtllib " + mtl.filename().string() + "\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nusemtl wood\nf 1/1 2/1 3/1\n");
		write_file(mtl, "newmtl wood\nKd 1 1 1\nmap_Kd " + texture + "\n");
	}

	// A test with a folder of its own: "source" holds what is imported, and "assets" is the assets directory
	class AssetImportTest : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			base = fs::temp_directory_path() /
				("asset_import_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			source = base / "source";
			assets = base / "assets";
			fs::create_directories(source);
			fs::create_directories(assets);
			ASSERT_TRUE(registry.scan(assets));
		}
		void TearDown() override
		{
			std::error_code ignored;
			fs::remove_all(base, ignored);
		}

		fs::path       base, source, assets;
		Asset_Registry registry;
		std::string    error;
	};
}

TEST_F(AssetImportTest, PlansAnObjModelWithItsMaterialsAndTextures)
{
	write_obj(source / "Crate.obj", "textures/wood.png");
	write_file(source / "textures" / "wood.png");
	write_file(source / "readme.txt"); // not referred to, so not copied

	const auto plan = Asset_Importer::plan_model(source / "Crate.obj", error);

	ASSERT_TRUE(plan) << error;
	EXPECT_EQ(plan->new_folder, "Crate");
	EXPECT_EQ(plan->main_file.generic_string(), "Crate.obj");
	EXPECT_EQ(targets_of(*plan), (std::set<std::string>{ "Crate.obj", "Crate.mtl", "textures/wood.png" }));
	EXPECT_TRUE(plan->warnings.empty()) << plan->warnings.front();
}

TEST_F(AssetImportTest, WarnsAboutAMaterialLibraryThatIsNotFound)
{
	write_obj(source / "crate.obj", "wood.png");
	fs::remove(source / "crate.mtl");

	const auto plan = Asset_Importer::plan_model(source / "crate.obj", error);

	ASSERT_TRUE(plan) << error;
	EXPECT_EQ(targets_of(*plan), (std::set<std::string>{ "crate.obj" }));
	ASSERT_FALSE(plan->warnings.empty());
	EXPECT_NE(plan->warnings.front().find("crate.mtl"), std::string::npos) << plan->warnings.front();
}

TEST_F(AssetImportTest, PlansTheTeapotOfTheEngineWithoutWarnings)
{
	const fs::path teapot = fs::path{ ENGINE_UNIT_TESTS_ASSETS_DIR } / "models" / "gltf" / "teapot" / "teapot.gltf";

	const auto plan = Asset_Importer::plan_model(teapot, error);

	ASSERT_TRUE(plan) << error;
	EXPECT_TRUE(targets_of(*plan).contains("teapot.bin"));
	EXPECT_TRUE(targets_of(*plan).contains("pot_basecolor.png"));
	EXPECT_TRUE(plan->warnings.empty()) << plan->warnings.front();
}

TEST_F(AssetImportTest, TheObjModelsOfTheEngineNameTheirMaterialLibrariesAsTheFilesAreNamed)
{
	// compared by name, letter case included, so that it also fails where the file system ignores the case (on Linux the model
	// would load without its materials)
	std::size_t libraries{ 0 };
	for (const auto& entry : fs::recursive_directory_iterator{ fs::path{ ENGINE_UNIT_TESTS_ASSETS_DIR } / "models" })
	{
		if (entry.path().extension() != ".obj")
			continue;
		std::ifstream obj{ entry.path() };
		for (std::string line; std::getline(obj, line);)
		{
			if (!line.starts_with("mtllib "))
				continue;
			std::string name = line.substr(7);
			while (!name.empty() && (name.back() == '\r' || name.back() == ' ')) name.pop_back();
			bool found{ false };
			for (const auto& file : fs::directory_iterator{ entry.path().parent_path() })
				found = found || file.path().filename().string() == name;
			EXPECT_TRUE(found) << entry.path().filename().string() << " names " << name;
			++libraries;
		}
	}
	EXPECT_GE(libraries, 2u);
}

TEST_F(AssetImportTest, PlansAGltfModelWithItsBufferAndImages)
{
	const fs::path cone = fs::path{ ENGINE_UNIT_TESTS_ASSETS_DIR } / "models" / "gltf" / "traffic_cone" / "traffic_cone.gltf";

	const auto plan = Asset_Importer::plan_model(cone, error);

	ASSERT_TRUE(plan) << error;
	const std::set<std::string> targets = targets_of(*plan);
	EXPECT_TRUE(targets.contains("traffic_cone.gltf"));
	EXPECT_TRUE(targets.contains("traffic_cone.bin"));
	EXPECT_TRUE(targets.contains("traffic_cone_mat_bcolor.png"));
	EXPECT_TRUE(plan->warnings.empty()) << plan->warnings.front();
}

TEST_F(AssetImportTest, KeepsTheLayoutOfTexturesAboveTheModel)
{
	write_obj(source / "pack" / "model" / "crate.obj", "../shared/wood.png");
	write_file(source / "pack" / "shared" / "wood.png");

	const auto plan = Asset_Importer::plan_model(source / "pack" / "model" / "crate.obj", error);

	ASSERT_TRUE(plan) << error;
	EXPECT_EQ(plan->main_file.generic_string(), "model/crate.obj");
	EXPECT_EQ(targets_of(*plan), (std::set<std::string>{ "model/crate.obj", "model/crate.mtl", "shared/wood.png" }));
}

TEST_F(AssetImportTest, FindsATextureByItsNameAsTheLoaderDoes)
{
	// the model names a folder that does not exist, and the texture is in "textures"
	write_obj(source / "crate.obj", "C:/somewhere/else/wood.png");
	write_file(source / "textures" / "wood.png");

	const auto plan = Asset_Importer::plan_model(source / "crate.obj", error);

	ASSERT_TRUE(plan) << error;
	EXPECT_TRUE(targets_of(*plan).contains("textures/wood.png"));
	EXPECT_TRUE(plan->warnings.empty()) << plan->warnings.front();
}

TEST_F(AssetImportTest, WarnsAboutATextureThatIsNotFound)
{
	write_obj(source / "crate.obj", "missing.png");

	const auto plan = Asset_Importer::plan_model(source / "crate.obj", error);

	ASSERT_TRUE(plan) << error;
	ASSERT_EQ(plan->warnings.size(), 1u);
	EXPECT_NE(plan->warnings.front().find("missing.png"), std::string::npos);
}

TEST_F(AssetImportTest, RefusesWhatIsNotAModel)
{
	write_file(source / "notes.txt");
	write_file(source / "broken.gltf", "not json");

	EXPECT_FALSE(Asset_Importer::plan_model(source / "notes.txt", error));
	EXPECT_NE(error.find("not a model"), std::string::npos) << error;
	error.clear();
	EXPECT_FALSE(Asset_Importer::plan_model(source / "broken.gltf", error));
	EXPECT_NE(error.find("Assimp cannot read"), std::string::npos) << error;
	error.clear();
	EXPECT_FALSE(Asset_Importer::plan_model(source / "absent.obj", error));
	EXPECT_NE(error.find("not a file"), std::string::npos) << error;
}

TEST_F(AssetImportTest, OrdersTheFacesOfACubemapByTheirNames)
{
	const std::vector<std::vector<std::string>> namings{
		{ "posx", "negx", "posy", "negy", "posz", "negz" },
		{ "sky_px", "sky_nx", "sky_py", "sky_ny", "sky_pz", "sky_nz" },
		{ "skyboxRight", "skyboxLeft", "skyboxTop", "skyboxBottom", "skyboxFront", "skyboxBack" },
		{ "cup_right", "cup_left", "cup_up", "cup_down", "cup_front", "cup_back" }, // "cup" is not "up"
	};
	for (const auto& names : namings)
	{
		// given in another order than the faces
		std::vector<fs::path> files;
		for (const std::size_t i : { 3u, 0u, 5u, 1u, 4u, 2u }) files.push_back(names[i] + ".png");

		const auto faces = Asset_Importer::order_cubemap_faces(files, error);

		ASSERT_TRUE(faces) << names.front() << ": " << error;
		for (std::size_t face{ 0 }; face < names.size(); ++face) EXPECT_EQ((*faces)[face].stem().string(), names[face]);
	}
}

TEST_F(AssetImportTest, RefusesFacesThatCannotBeToldApart)
{
	// two images for the same face, and numbered images
	EXPECT_FALSE(Asset_Importer::order_cubemap_faces({ "right.png", "px.png", "top.png", "bottom.png", "front.png", "back.png" }, error));
	EXPECT_FALSE(Asset_Importer::order_cubemap_faces({ "1.png", "2.png", "3.png", "4.png", "5.png", "6.png" }, error));
	EXPECT_NE(error.find("cannot be told"), std::string::npos) << error;
	EXPECT_FALSE(Asset_Importer::order_cubemap_faces({ "right.png" }, error));
}

TEST_F(AssetImportTest, PlansACubemapWithTheNamesOfItsFaces)
{
	std::vector<fs::path> files;
	for (const char* name : { "right", "left", "top", "bottom", "front", "back" })
	{
		files.push_back(source / "my_sky" / (std::string{ name } + ".JPG"));
		write_file(files.back(), name);
	}

	const auto plan = Asset_Importer::plan_skybox(files, error);
	ASSERT_TRUE(plan) << error;
	EXPECT_EQ(plan->new_folder, "my_sky");

	std::vector<fs::path> created;
	ASSERT_TRUE(registry.import_files(plan->files, "", plan->new_folder, created, error)) << error;
	EXPECT_EQ(read_file(assets / "my_sky" / "posx.jpg"), "right");
	EXPECT_EQ(read_file(assets / "my_sky" / "negz.jpg"), "back");
	ASSERT_NE(registry.find_by_path("my_sky"), nullptr); // a skybox asset
	EXPECT_EQ(registry.find_by_path("my_sky")->type, Asset_Type::SKYBOX);
}

TEST_F(AssetImportTest, PlansAnHdrSkyboxAndTexturesAndRefusesOtherFiles)
{
	write_file(source / "sky.hdr");
	write_file(source / "a.png");
	write_file(source / "notes.txt");

	const auto hdr = Asset_Importer::plan_skybox({ source / "sky.hdr" }, error);
	ASSERT_TRUE(hdr) << error;
	EXPECT_TRUE(hdr->new_folder.empty());
	EXPECT_EQ(hdr->main_file.generic_string(), "sky.hdr");
	EXPECT_FALSE(Asset_Importer::plan_skybox({ source / "a.png" }, error));
	EXPECT_FALSE(Asset_Importer::plan_skybox({ source / "sky.hdr", source / "a.png" }, error));

	const auto textures = Asset_Importer::plan_textures({ source / "a.png" }, error);
	ASSERT_TRUE(textures) << error;
	EXPECT_EQ(targets_of(*textures), (std::set<std::string>{ "a.png" }));
	EXPECT_FALSE(Asset_Importer::plan_textures({ source / "a.png", source / "notes.txt" }, error));
	EXPECT_FALSE(Asset_Importer::plan_textures({}, error));
}

TEST_F(AssetImportTest, ImportsAModelIntoANewFolderWithoutOverwriting)
{
	write_obj(source / "crate.obj", "wood.png");
	write_file(source / "wood.png", "wood");
	const auto plan = Asset_Importer::plan_model(source / "crate.obj", error);
	ASSERT_TRUE(plan) << error;

	std::vector<fs::path> first, second;
	ASSERT_TRUE(registry.import_files(plan->files, "", plan->new_folder, first, error)) << error;
	write_file(assets / "crate" / "wood.png", "changed");
	ASSERT_TRUE(registry.import_files(plan->files, "", plan->new_folder, second, error)) << error;

	ASSERT_EQ(first.size(), 1u);
	ASSERT_EQ(second.size(), 1u);
	EXPECT_EQ(first.front().generic_string(), "crate");
	EXPECT_EQ(second.front().generic_string(), "crate (2)");
	EXPECT_EQ(read_file(assets / "crate" / "wood.png"), "changed"); // not overwritten
	EXPECT_EQ(read_file(assets / "crate (2)" / "wood.png"), "wood");
	EXPECT_NE(registry.find_by_path("crate (2)/crate.obj"), nullptr);
}

TEST_F(AssetImportTest, GivesFilesImportedIntoAFolderUniqueNames)
{
	write_file(source / "a.png", "new");
	write_file(assets / "a.png", "old");
	ASSERT_TRUE(registry.scan(assets));

	std::vector<fs::path> created;
	ASSERT_TRUE(registry.import_files({ { source / "a.png", "a.png" } }, "", "", created, error)) << error;

	ASSERT_EQ(created.size(), 1u);
	EXPECT_EQ(created.front().generic_string(), "a (2).png");
	EXPECT_EQ(read_file(assets / "a.png"), "old");
	EXPECT_EQ(read_file(assets / "a (2).png"), "new");
}

TEST_F(AssetImportTest, RefusesImportsThatWouldLeaveTheAssetsAndCopiesNothing)
{
	write_file(source / "a.png");
	std::vector<fs::path> created;

	EXPECT_FALSE(registry.import_files({ { source / "a.png", "../a.png" } }, "", "pack", created, error));
	EXPECT_FALSE(registry.import_files({ { source / "a.png", "sub/a.png" } }, "", "", created, error));
	EXPECT_FALSE(registry.import_files({ { source / "a.png", "a.png" } }, "no such folder", "", created, error));
	EXPECT_FALSE(registry.import_files({ { source / "a.png", "a.png" } }, "..", "", created, error));
	EXPECT_FALSE(registry.import_files({ { source / "a.png", "a.png" } }, "", "bad/name", created, error));
	EXPECT_FALSE(registry.import_files({ { source / "a.png", "a.png" }, { source / "absent.png", "b.png" } }, "", "pack", created, error));
	// two files with the same target: the second one cannot be copied, and the new folder is removed
	EXPECT_FALSE(registry.import_files({ { source / "a.png", "same.png" }, { source / "a.png", "same.png" } }, "", "pack", created, error));

	EXPECT_TRUE(created.empty());
	EXPECT_TRUE(fs::is_empty(assets));
	EXPECT_FALSE(fs::exists(base / "a.png"));
}

TEST_F(AssetImportTest, DuplicatesAssetsOfOneFile)
{
	write_file(assets / "shapes" / "cube.shape.json", "cube");
	ASSERT_TRUE(registry.scan(assets));

	fs::path copy;
	ASSERT_TRUE(registry.duplicate("shapes/cube.shape.json", copy, error)) << error;

	EXPECT_EQ(copy.generic_string(), "shapes/cube (2).shape.json");
	EXPECT_EQ(read_file(assets / copy), "cube");
	ASSERT_NE(registry.find_by_path(copy), nullptr);
	EXPECT_EQ(registry.find_by_path(copy)->type, Asset_Type::SHAPE);
}

TEST_F(AssetImportTest, RefusesToDuplicateWhatIsNotOneFileOfItsOwn)
{
	write_file(assets / "m.material.json");
	write_file(assets / "model" / "crate.obj");
	for (const char* face : { "posx", "negx", "posy", "negy", "posz", "negz" }) write_file(assets / "sky" / (std::string{ face } + ".png"));
	ASSERT_TRUE(registry.scan(assets));

	EXPECT_NE(registry.get_duplicate_error("m.material.json").find("material"), std::string::npos);
	EXPECT_NE(registry.get_duplicate_error("model/crate.obj").find("model"), std::string::npos);
	EXPECT_NE(registry.get_duplicate_error("sky").find("cubemap"), std::string::npos);
	EXPECT_FALSE(registry.get_duplicate_error("model").empty()); // a folder
	fs::path copy;
	EXPECT_FALSE(registry.duplicate("sky", copy, error));
}
