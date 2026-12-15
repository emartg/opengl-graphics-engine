/*
 * TextureTest.cpp
 * This file contains the unit tests of the Texture class that need no OpenGL context: the lowest value of each channel of an
 * image, which tells the renderer whether a texture has translucent texels. Loading a texture needs a context, so it is
 * covered by the smoke tests of the App, whose scenes use textured models.
 */

#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include "core/texture/Texture.h"

TEST(TextureTest, FindsTheLowestValueOfEachChannelOfAnImage)
{
	// two texels of red, green, blue, and alpha
	const std::vector<unsigned char> image{ 255, 128, 0, 255, 51, 255, 102, 204 };

	const glm::vec4 lowest = Texture::get_lowest_channel_values(image.data(), 2, 1, 4);

	EXPECT_FLOAT_EQ(lowest.r, 51.0f / 255.0f);
	EXPECT_FLOAT_EQ(lowest.g, 128.0f / 255.0f);
	EXPECT_FLOAT_EQ(lowest.b, 0.0f);
	EXPECT_FLOAT_EQ(lowest.a, 204.0f / 255.0f);
}

TEST(TextureTest, AnImageWithAnOpaqueAlphaChannelHasNoTranslucentTexels)
{
	// an RGBA image whose alpha is 255 everywhere is as opaque as an RGB image
	const std::vector<unsigned char> image{ 10, 20, 30, 255, 40, 50, 60, 255, 70, 80, 90, 255, 0, 0, 0, 255 };

	EXPECT_FLOAT_EQ(Texture::get_lowest_channel_values(image.data(), 2, 2, 4).a, 1.0f);
}

TEST(TextureTest, ReadsTheChannelsThatAnImageDoesNotHaveAsAShaderSamplesThem)
{
	// a missing green or blue channel is sampled as 0, and a missing alpha channel as 1
	const std::vector<unsigned char> grey{ 200, 100 };
	EXPECT_EQ(Texture::get_lowest_channel_values(grey.data(), 2, 1, 1), (glm::vec4{ 100.0f / 255.0f, 0.0f, 0.0f, 1.0f }));

	const std::vector<unsigned char> red_green{ 200, 50, 100, 150 };
	EXPECT_EQ(Texture::get_lowest_channel_values(red_green.data(), 2, 1, 2), (glm::vec4{ 100.0f / 255.0f, 50.0f / 255.0f, 0.0f, 1.0f }));

	const std::vector<unsigned char> rgb{ 255, 255, 255, 0, 51, 102 };
	EXPECT_EQ(Texture::get_lowest_channel_values(rgb.data(), 2, 1, 3), (glm::vec4{ 0.0f, 51.0f / 255.0f, 102.0f / 255.0f, 1.0f }));
}

TEST(TextureTest, ReadsEveryTexelOfAnImage)
{
	// only the last texel is translucent, after texels whose color channels have already reached 0
	std::vector<unsigned char> image(4 * 64 * 64, 255);
	for (std::size_t texel = 0; texel < 64 * 64; ++texel) image[texel * 4] = image[texel * 4 + 1] = image[texel * 4 + 2] = 0;
	image.back() = 254;

	EXPECT_FLOAT_EQ(Texture::get_lowest_channel_values(image.data(), 64, 64, 4).a, 254.0f / 255.0f);
}

TEST(TextureTest, AnImageWithoutTexelsOrWithAnUnknownLayoutIsOpaqueWhite)
{
	const std::vector<unsigned char> image{ 0, 0, 0, 0, 0 };

	EXPECT_EQ(Texture::get_lowest_channel_values(nullptr, 1, 1, 4), glm::vec4{ 1.0f });
	EXPECT_EQ(Texture::get_lowest_channel_values(image.data(), 0, 1, 4), glm::vec4{ 1.0f });
	EXPECT_EQ(Texture::get_lowest_channel_values(image.data(), 1, 0, 4), glm::vec4{ 1.0f });
	EXPECT_EQ(Texture::get_lowest_channel_values(image.data(), 1, 1, 0), glm::vec4{ 1.0f });
	EXPECT_EQ(Texture::get_lowest_channel_values(image.data(), 1, 1, 5), glm::vec4{ 1.0f });
}
