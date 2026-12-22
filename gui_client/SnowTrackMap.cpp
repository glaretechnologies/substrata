/*=====================================================================
SnowTrackMap.cpp
----------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#include "SnowTrackMap.h"


#include <opengl/OpenGLEngine.h>
#include <opengl/OpenGLTexture.h>
#include <maths/mathstypes.h>
#include <tracy/Tracy.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>


static const int MAP_RES = 2048; // Must be a power of 2.
static const int WRAP_MASK = MAP_RES - 1;
static const int TEXELS_PER_METRE = 32;
// The width of the map is MAP_RES / TEXELS_PER_METRE = 64 m.  NOTE: needs to match SNOW_TRACK_MAP_WIDTH in phong_frag_shader.glsl.

static const float MAX_TRACK_DEPTH = 0.1f; // Depth in metres corresponding to a texel value of 255.  NOTE: needs to match SNOW_TRACK_MAX_DEPTH in phong_frag_shader.glsl.
static const float TRACK_EDGE_WIDTH = 0.04f; // Width of the sloping side of a track, in metres.

static const int WINDOW_STEP_M = 1; // The window moves in steps of this many metres, so that most frames don't need any clearing.


SnowTrackMap::SnowTrackMap(OpenGLEngine* opengl_engine_)
:	opengl_engine(opengl_engine_),
	window_x0(0),
	window_y0(0)
{
	track_dirty_rect = IntRect({0, 0, 0, 0});
}


SnowTrackMap::~SnowTrackMap()
{
	if(texture)
		opengl_engine->setSnowTrackTexture(nullptr);
}


void SnowTrackMap::clear()
{
	if(!texture)
		return;

	clearRect(IntRect({window_x0, window_y0, window_x0 + MAP_RES, window_y0 + MAP_RES}));
	track_dirty_rect = IntRect({0, 0, 0, 0});
}


// Splits a rectangle in unwrapped texel coordinates, with width and height <= MAP_RES, into up to 4 rectangles in wrapped texel coordinates.
// Returns the number of rectangles.
int SnowTrackMap::splitWrappedRect(const IntRect& rect, IntRect pieces_out[4])
{
	const int w = rect.x1 - rect.x0;
	const int h = rect.y1 - rect.y0;
	assert(w >= 0 && w <= MAP_RES && h >= 0 && h <= MAP_RES);

	const int wrapped_x0 = rect.x0 & WRAP_MASK;
	const int wrapped_y0 = rect.y0 & WRAP_MASK;
	const int first_w = myMin(w, MAP_RES - wrapped_x0);
	const int first_h = myMin(h, MAP_RES - wrapped_y0);

	const int xs[2][2] = { { wrapped_x0, wrapped_x0 + first_w }, { 0, w - first_w } };
	const int ys[2][2] = { { wrapped_y0, wrapped_y0 + first_h }, { 0, h - first_h } };

	int num = 0;
	for(int j=0; j<2; ++j)
	for(int i=0; i<2; ++i)
		if((xs[i][1] > xs[i][0]) && (ys[j][1] > ys[j][0]))
			pieces_out[num++] = IntRect({xs[i][0], ys[j][0], xs[i][1], ys[j][1]});
	return num;
}


// Zeroes the texels in the rectangle.  Only marks it for uploading if there were any tracks in it.
void SnowTrackMap::clearRect(const IntRect& rect)
{
	IntRect pieces[4];
	const int num_pieces = splitWrappedRect(rect, pieces);

	bool had_tracks = false;
	for(int i=0; i<num_pieces; ++i)
		for(int y=pieces[i].y0; y<pieces[i].y1; ++y)
		{
			uint8* const row_begin = data.data() + (size_t)y * MAP_RES + pieces[i].x0;
			uint8* const row_end   = data.data() + (size_t)y * MAP_RES + pieces[i].x1;
			if(std::any_of(row_begin, row_end, [](uint8 v) { return v != 0; }))
			{
				had_tracks = true;
				std::memset(row_begin, 0, row_end - row_begin);
			}
		}

	if(had_tracks)
		cleared_rects.push_back(rect);
}


void SnowTrackMap::addCapsuleTrack(const Vec4f& a_ws, const Vec4f& b_ws, float half_width, float depth)
{
	if(!texture || !a_ws.isFinite() || !b_ws.isFinite())
		return;

	// Work relative to the window corner, in metres, to keep precision far from the world origin.
	const double texel_w = 1.0 / TEXELS_PER_METRE;
	const float a_x = (float)(a_ws[0] - window_x0 * texel_w);
	const float a_y = (float)(a_ws[1] - window_y0 * texel_w);
	const float b_x = (float)(b_ws[0] - window_x0 * texel_w);
	const float b_y = (float)(b_ws[1] - window_y0 * texel_w);

	const float radius = half_width + TRACK_EDGE_WIDTH * 0.5f; // Distance from the capsule axis at which the depth reaches zero.

	// Get bounds in texels, relative to the window corner.  Clamp as floats, so that positions far outside of the window don't overflow the int conversion.
	const float res = (float)MAP_RES;
	const int begin_x = (int)myClamp(std::floor((myMin(a_x, b_x) - radius) * TEXELS_PER_METRE), 0.f, res);
	const int begin_y = (int)myClamp(std::floor((myMin(a_y, b_y) - radius) * TEXELS_PER_METRE), 0.f, res);
	const int end_x   = (int)myClamp(std::ceil ((myMax(a_x, b_x) + radius) * TEXELS_PER_METRE), 0.f, res);
	const int end_y   = (int)myClamp(std::ceil ((myMax(a_y, b_y) + radius) * TEXELS_PER_METRE), 0.f, res);
	if(begin_x >= end_x || begin_y >= end_y)
		return; // Outside of window

	const float ab_x = b_x - a_x;
	const float ab_y = b_y - a_y;
	const float ab_len2 = ab_x*ab_x + ab_y*ab_y;
	const float recip_ab_len2 = (ab_len2 > 1.0e-8f) ? (1.f / ab_len2) : 0.f;
	const float max_val = myClamp(depth / MAX_TRACK_DEPTH, 0.f, 1.f) * 255.f;

	for(int y=begin_y; y<end_y; ++y)
	{
		uint8* const row = data.data() + (size_t)((window_y0 + y) & WRAP_MASK) * MAP_RES;
		const float p_y = (y + 0.5f) * (float)texel_w - a_y;
		for(int x=begin_x; x<end_x; ++x)
		{
			// Get distance to the capsule axis
			const float p_x = (x + 0.5f) * (float)texel_w - a_x;
			const float t = myClamp((p_x * ab_x + p_y * ab_y) * recip_ab_len2, 0.f, 1.f);
			const float d_x = p_x - ab_x * t;
			const float d_y = p_y - ab_y * t;
			const float dist = std::sqrt(d_x*d_x + d_y*d_y);

			const float s = myClamp((radius - dist) * (1.f / TRACK_EDGE_WIDTH), 0.f, 1.f);
			const uint8 val = (uint8)(max_val * (s * s * (3.f - 2.f * s)) + 0.5f);

			uint8& texel = row[(window_x0 + x) & WRAP_MASK];
			texel = myMax(texel, val); // Snow stays pressed down as far as it has ever been.
		}
	}

	const IntRect rect({window_x0 + begin_x, window_y0 + begin_y, window_x0 + end_x, window_y0 + end_y});
	if(track_dirty_rect.x0 >= track_dirty_rect.x1)
		track_dirty_rect = rect;
	else
		track_dirty_rect = IntRect({
			myMin(track_dirty_rect.x0, rect.x0), myMin(track_dirty_rect.y0, rect.y0),
			myMax(track_dirty_rect.x1, rect.x1), myMax(track_dirty_rect.y1, rect.y1)
		});
}


void SnowTrackMap::think(const Vec3d& campos, bool snow_enabled)
{
	ZoneScoped; // Tracy profiler

	if(!snow_enabled)
	{
		if(texture)
		{
			opengl_engine->setSnowTrackTexture(nullptr);
			texture = nullptr;
			std::vector<uint8>().swap(data); // Free memory
			cleared_rects.clear();
			track_dirty_rect = IntRect({0, 0, 0, 0});
		}
		return;
	}

	if(!campos.isFinite())
		return;

	// Compute new window position
	const double max_coord = 1.0e7; // Avoid integer overflow
	const int new_x0 = (int)std::floor(myClamp(campos.x, -max_coord, max_coord) / WINDOW_STEP_M + 0.5) * WINDOW_STEP_M * TEXELS_PER_METRE - MAP_RES/2;
	const int new_y0 = (int)std::floor(myClamp(campos.y, -max_coord, max_coord) / WINDOW_STEP_M + 0.5) * WINDOW_STEP_M * TEXELS_PER_METRE - MAP_RES/2;

	if(!texture)
	{
		data.assign((size_t)MAP_RES * (MAP_RES + 1), 0); // Has an extra row, as loadRegionIntoExistingTexture() needs a full row stride of source data for each row of the region.

		texture = new OpenGLTexture(MAP_RES, MAP_RES, opengl_engine, ArrayRef<uint8>(data.data(), (size_t)MAP_RES * MAP_RES),
			OpenGLTextureFormat::Format_Greyscale_Uint8, OpenGLTexture::Filtering_Fancy, OpenGLTexture::Wrapping_Repeat);
		opengl_engine->setSnowTrackTexture(texture);

		window_x0 = new_x0;
		window_y0 = new_y0;
	}

	// Move the window, clearing the parts of it that were not in the old window.
	if((new_x0 != window_x0) || (new_y0 != window_y0))
	{
		const int dx = new_x0 - window_x0;
		const int dy = new_y0 - window_y0;
		window_x0 = new_x0;
		window_y0 = new_y0;

		if(std::abs(dx) >= MAP_RES || std::abs(dy) >= MAP_RES)
			clear();
		else
		{
			const int new_x1 = new_x0 + MAP_RES;
			const int new_y1 = new_y0 + MAP_RES;
			if(dx > 0)
				clearRect(IntRect({new_x1 - dx, new_y0, new_x1, new_y1}));
			else if(dx < 0)
				clearRect(IntRect({new_x0, new_y0, new_x0 - dx, new_y1}));

			if(dy > 0)
				clearRect(IntRect({new_x0, new_y1 - dy, new_x1, new_y1}));
			else if(dy < 0)
				clearRect(IntRect({new_x0, new_y0, new_x1, new_y0 - dy}));
		}
	}

	// Upload changes
	if(track_dirty_rect.x0 < track_dirty_rect.x1)
	{
		cleared_rects.push_back(track_dirty_rect);
		track_dirty_rect = IntRect({0, 0, 0, 0});
	}

	if(!cleared_rects.empty())
	{
		for(size_t i=0; i<cleared_rects.size(); ++i)
		{
			IntRect pieces[4];
			const int num_pieces = splitWrappedRect(cleared_rects[i], pieces);
			for(int z=0; z<num_pieces; ++z)
			{
				const IntRect& piece = pieces[z];
				const size_t offset = (size_t)piece.y0 * MAP_RES + piece.x0;
				texture->loadRegionIntoExistingTexture(/*mipmap level=*/0, piece.x0, piece.y0, /*z=*/0, piece.x1 - piece.x0, piece.y1 - piece.y0, /*region depth=*/1,
					/*src row stride=*/MAP_RES, ArrayRef<uint8>(data.data() + offset, data.size() - offset), /*bind needed=*/true);
			}
		}
		cleared_rects.clear();

		texture->buildMipMaps();
	}
}
