/*=====================================================================
SnowTrackMap.h
--------------
Copyright Glare Technologies Limited 2026 -
=====================================================================*/
#pragma once


#include <maths/Vec4f.h>
#include <maths/vec3.h>
#include <utils/RefCounted.h>
#include <utils/Reference.h>
#include <vector>
class OpenGLEngine;
class OpenGLTexture;


/*=====================================================================
SnowTrackMap
------------
A top-down map of how far the snow around the camera has been pressed down, e.g. by snowboards.
The phong fragment shader uses it to draw grooves in the snow, see snowTrackFrac() in phong_frag_shader.glsl.

The map covers a square window around the camera.  Texels are at fixed world-space positions, and the map is addressed with wrapping, so
when the camera moves only the strips of the map that are newly inside the window need to be cleared.
Tracks that leave the window are lost.

The map is drawn on the CPU, and the changed parts are uploaded to the texture in think().
Memory is only used while snow is enabled.
=====================================================================*/
class SnowTrackMap final : public RefCounted
{
public:
	SnowTrackMap(OpenGLEngine* opengl_engine);
	~SnowTrackMap();

	// Remove all tracks
	void clear();

	// Press the snow down in the capsule with axis from a_ws to b_ws.  Just uses the x and y coordinates.
	// Does nothing if snow is not enabled.
	void addCapsuleTrack(const Vec4f& a_ws, const Vec4f& b_ws, float half_width, float depth);

	// Moves the window to the camera position, and uploads changes to the texture.  Call once per frame.
	void think(const Vec3d& campos, bool snow_enabled);

private:
	GLARE_DISABLE_COPY(SnowTrackMap)

	struct IntRect
	{
		int x0, y0, x1, y1; // x1 and y1 are exclusive.
	};

	static int splitWrappedRect(const IntRect& rect, IntRect pieces_out[4]);
	void clearRect(const IntRect& rect);

	OpenGLEngine* opengl_engine;
	Reference<OpenGLTexture> texture; // Null while snow is not enabled.
	std::vector<uint8> data; // Row-major.  Empty while snow is not enabled.

	// Unwrapped texel coordinates of the lower left corner of the window.  Unwrapped texel (0, 0) has its lower left corner at the world space origin.
	int window_x0, window_y0;

	std::vector<IntRect> cleared_rects; // Cleared since last upload, unwrapped texel coordinates.
	IntRect track_dirty_rect; // Bounds of tracks added since last upload, unwrapped texel coordinates.  Empty if x0 >= x1.
};
