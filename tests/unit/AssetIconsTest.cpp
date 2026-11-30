/*
 * AssetIconsTest.cpp
 * This file tests the Asset_Icons class: the icon of each type of asset and of each kind of light, and the image files
 * of the icons in the engine's resources directory.
 */

#include <gtest/gtest.h>

#include "core/asset/Asset_Icons.h"

#include <stb_image.h>

#include <algorithm>
#include <filesystem>
#include <set>
#include <string>

namespace fs = std::filesystem;

namespace
{
	// Returns true if a folder holds a file with exactly that name, with the case of its letters (which Windows ignores
	// when it opens a file, and Linux does not)
	bool has_file_with_exact_name(const fs::path& folder, const std::string& name)
	{
		return std::any_of(fs::directory_iterator{ folder }, fs::directory_iterator{}, [&name](const fs::directory_entry& entry) {
			return entry.is_regular_file() && entry.path().filename().string() == name;
		});
	}
} // namespace

TEST(AssetIconsTest, EachTypeOfAssetHasItsIcon)
{
	EXPECT_EQ(Asset_Icons::get_icon(Asset_Type::MATERIAL), Asset_Icon::MATERIAL);
	EXPECT_EQ(Asset_Icons::get_icon(Asset_Type::MODEL), Asset_Icon::MODEL);
	EXPECT_EQ(Asset_Icons::get_icon(Asset_Type::SHAPE), Asset_Icon::SHAPE);
	EXPECT_EQ(Asset_Icons::get_icon(Asset_Type::SKYBOX), Asset_Icon::SKYBOX);
	EXPECT_EQ(Asset_Icons::get_icon(Asset_Type::TEXTURE), Asset_Icon::TEXTURE);
}

TEST(AssetIconsTest, EachKindOfLightHasItsIcon)
{
	EXPECT_EQ(Asset_Icons::get_icon(Asset_Type::LIGHT, Light_Type::DIRECTIONAL_LIGHT), Asset_Icon::DIRECTIONAL_LIGHT);
	EXPECT_EQ(Asset_Icons::get_icon(Asset_Type::LIGHT, Light_Type::POINT_LIGHT), Asset_Icon::POINT_LIGHT);
	EXPECT_EQ(Asset_Icons::get_icon(Asset_Type::LIGHT, Light_Type::SPOTLIGHT), Asset_Icon::SPOTLIGHT);
}

TEST(AssetIconsTest, ALightOfAnUnknownKindHasTheGeneralIcon)
{
	EXPECT_EQ(Asset_Icons::get_icon(Asset_Type::LIGHT), Asset_Icon::LIGHT);
	EXPECT_EQ(Asset_Icons::get_icon(Asset_Type::LIGHT, Light_Type::UNDEFINED), Asset_Icon::LIGHT);
}

TEST(AssetIconsTest, TheKindOfLightOnlyMattersForLights)
{
	EXPECT_EQ(Asset_Icons::get_icon(Asset_Type::MODEL, Light_Type::SPOTLIGHT), Asset_Icon::MODEL);
}

TEST(AssetIconsTest, EveryIconHasAnImageOfItsOwnInTheResources)
{
	const fs::path        resources{ ENGINE_UNIT_TESTS_RESOURCES_DIR };
	std::set<std::string> paths;
	for (const Asset_Icon icon : Asset_Icons::ALL)
	{
		const fs::path relative_path{ Asset_Icons::get_resource_path(icon) };
		SCOPED_TRACE(relative_path.generic_string());
		EXPECT_TRUE(paths.insert(relative_path.generic_string()).second);
		ASSERT_TRUE(has_file_with_exact_name(resources / relative_path.parent_path(), relative_path.filename().string()));

		// a square image with an alpha channel
		int width{ 0 }, height{ 0 }, channels{ 0 };
		ASSERT_EQ(stbi_info((resources / relative_path).string().c_str(), &width, &height, &channels), 1);
		EXPECT_EQ(width, height);
		EXPECT_EQ(channels, 4);
	}

	// every image of the folder is the one of an icon
	for (const fs::directory_entry& entry : fs::directory_iterator{ resources / "icons" })
		EXPECT_TRUE(paths.contains("icons/" + entry.path().filename().string())) << entry.path().filename().string();
}
