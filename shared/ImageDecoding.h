/*=====================================================================
ImageDecoding.h
---------------
Copyright Glare Technologies Limited 2022 -
=====================================================================*/
#pragma once


#include "../utils/Reference.h"
#include "../utils/Exception.h"
#include "../utils/string_view.h"
#include "../utils/ArrayRef.h"
#include <string>
#include <vector>
class Map2D;
namespace glare { class Allocator; }


/*=====================================================================
ImageDecoding
---------------

=====================================================================*/
class ImageDecoding
{
public:

	struct ImageDecodingOptions
	{
		ImageDecodingOptions();
		bool ETC_support;
		size_t max_num_pixels; // Images with more pixels than this are rejected before being decoded, if the decoder supports it (currently PNG and JPEG).  Decoders also have their own limits.
		size_t max_dim; // If > 0, decoders that support mip-skipping (Basis, KTX, KTX2) will skip top MIP levels so width and height are <= max_dim.
		bool allow_1_bit_image_map; // If true, 1-bit greyscale PNGs are returned as an ImageMapUInt1 instead of expanding to an 8-bit ImageMapUInt8.
	};

	// Decode image from disk
	static Reference<Map2D> decodeImage(const std::string& indigo_base_dir, const std::string& path, glare::Allocator* mem_allocator = NULL, const ImageDecodingOptions& options = ImageDecodingOptions());

	static Reference<Map2D> decodeImageFromBuffer(const std::string& indigo_base_dir, const std::string& path, ArrayRef<uint8> texture_data_buf, glare::Allocator* mem_allocator = NULL, const ImageDecodingOptions& options = ImageDecodingOptions());

	static bool isSupportedImageExtension(string_view extension);

	static bool hasSupportedImageExtension(string_view path);

	static bool areMagicBytesValid(const void* data, size_t data_len, string_view extension);
};
