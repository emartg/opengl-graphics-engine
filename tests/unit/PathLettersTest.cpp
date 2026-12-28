/*
 * PathLettersTest.cpp
 * This file tests that the names of folders and files can have any letter: accents, Greek, Cyrillic, and Japanese. On
 * Windows that needs the code page UTF-8, which the executable of the tests sets as an application does: with the
 * manifest of engine_use_utf8_code_page (in its CMakeLists.txt) and with a call to std::setlocale.
 */

#include <chrono>
#include <clocale>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include <gtest/gtest.h>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>

#include <stb_image.h>

#include "core/asset/Asset_Importer.h"
#include "core/asset/Asset_Registry.h"
#include "core/model/Assimp_Model.h"
#include "core/utils/string/String_Utils.h"

namespace fs = std::filesystem;

namespace
{
	// A name, by what it has
	struct Letters
	{
		const char*    label;
		const char8_t* name;
	};

	// Shows the label in the name of the test, and not the bytes of the name
	void PrintTo(const Letters& letters, std::ostream* stream)
	{
		*stream << letters.label;
	}

	// The bytes of a text in UTF-8, as the engine and the GUI use them
	std::string to_text(const char8_t* text)
	{
		return reinterpret_cast<const char*>(text);
	}

	// A test with a folder of its own, whose name and whose files have the letters
	class PathLettersTest : public ::testing::TestWithParam<Letters>
	{
	protected:
		void SetUp() override
		{
			previous_locale = std::setlocale(LC_CTYPE, nullptr);
#ifdef _WIN32
			ASSERT_NE(std::setlocale(LC_CTYPE, ".UTF-8"), nullptr);
#endif
			name                = to_text(GetParam().name);
			const auto now      = std::chrono::steady_clock::now().time_since_epoch().count();
			base                = fs::temp_directory_path() / ("engine_path_letters_test_" + std::to_string(now));
			root                = base / fs::path{ GetParam().name };
			const fs::path file = fs::path{ GetParam().name } += u8".obj";
			model               = root / file;
			fs::create_directories(root);
			std::ofstream{ model, std::ios::binary } << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
		}

		void TearDown() override
		{
			std::error_code error;
			fs::remove_all(base, error);
			std::setlocale(LC_CTYPE, previous_locale.c_str());
		}

		std::string previous_locale;
		std::string name;  // the letters, in UTF-8
		fs::path    base;  // the temporary folder of the test
		fs::path    root;  // the folder with the letters, inside it
		fs::path    model; // a model file with the letters, in the folder
	};

	INSTANTIATE_TEST_SUITE_P(
		Letters,
		PathLettersTest,
		::testing::Values(
			Letters{ "Accents", u8"caf\u00e9_\u00f1" },
			Letters{ "Greek", u8"\u0395\u03bb\u03bb\u03ac\u03b4\u03b1" },
			Letters{ "Cyrillic", u8"\u041c\u043e\u0434\u0435\u043b\u044c" },
			Letters{ "Japanese", u8"\u65e5\u672c\u8a9e" }),
		[](const auto& info) { return std::string{ info.param.label }; });
} // namespace

TEST_P(PathLettersTest, APathAndItsTextAreTheSame)
{
	EXPECT_EQ(model.filename().string(), name + ".obj");
	EXPECT_TRUE(fs::is_regular_file(fs::path{ model.string() }));
}

TEST_P(PathLettersTest, TheRegistryFindsTheFile)
{
	Asset_Registry registry;
	ASSERT_TRUE(registry.scan(root));
	ASSERT_EQ(registry.get_assets().size(), 1u);
	EXPECT_EQ(registry.get_assets().front().name, name);
	EXPECT_EQ(registry.get_assets().front().path.generic_string(), name + ".obj");
}

TEST_P(PathLettersTest, AFolderAndANewNameKeepTheLetters)
{
	Asset_Registry registry;
	ASSERT_TRUE(registry.scan(root));
	fs::path    result;
	std::string error;
	ASSERT_TRUE(registry.create_folder("", name, result, error)) << error;
	EXPECT_TRUE(fs::is_directory(root / fs::path{ GetParam().name }));

	std::ofstream{ root / "stone.png", std::ios::binary } << "data";
	ASSERT_TRUE(registry.scan(root));
	ASSERT_TRUE(registry.rename("stone.png", name, result, error)) << error;
	EXPECT_TRUE(fs::is_regular_file(root / (fs::path{ GetParam().name } += u8".png")));
}

TEST_P(PathLettersTest, AModelIsImportedAndRead)
{
	std::string error;
	const auto  plan = Asset_Importer::plan_model(model, error);
	ASSERT_TRUE(plan) << error;
	EXPECT_EQ(plan->new_folder, name);

	Asset_Registry registry;
	ASSERT_TRUE(registry.scan(root));
	std::vector<fs::path> created;
	ASSERT_TRUE(registry.import_files(plan->files, "", plan->new_folder, created, error)) << error;
	EXPECT_TRUE(fs::is_regular_file(root / fs::path{ GetParam().name } / model.filename()));

	Assimp::Importer importer;
	const aiScene*   scene = importer.ReadFile(model.generic_string(), Assimp_Model::IMPORT_FLAGS);
	ASSERT_NE(scene, nullptr) << importer.GetErrorString();
	EXPECT_EQ(scene->mNumMeshes, 1u);
}

TEST_P(PathLettersTest, AnImageIsRead)
{
	const fs::path image = root / (fs::path{ GetParam().name } += u8".png");
	fs::copy_file(fs::path{ ENGINE_UNIT_TESTS_RESOURCES_DIR } / "icons" / "folder.png", image);
	int width{ 0 }, height{ 0 }, channels{ 0 };
	EXPECT_EQ(stbi_info(image.string().c_str(), &width, &height, &channels), 1);
	EXPECT_GT(width, 0);
}

TEST_P(PathLettersTest, TheChangeOfCaseKeepsTheLetters)
{
	// only the letters of ASCII change: changing a byte of another letter would break it
	EXPECT_EQ(String_Utils::to_lowercase("A" + name), "a" + name);
	EXPECT_EQ(String_Utils::to_uppercase(name).size(), name.size());
	for (std::size_t i{ 0 }; i < name.size(); ++i)
		if (static_cast<unsigned char>(name[i]) >= 0x80)
			EXPECT_EQ(String_Utils::to_uppercase(name)[i], name[i]);
}
