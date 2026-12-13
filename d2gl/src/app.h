/*
	D2GL: Diablo 2 LoD Glide/DDraw to OpenGL Wrapper.
	Copyright (C) 2023  Bayaraa

	This program is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#pragma once

#include "graphic/context.h"
#include "types.h"

// #define _DEBUG 1
// #define _HDTEXT 1

namespace d2gl {

// clang-format off
struct D2GLApp {
#ifdef _DEBUG
	const bool debug = true;
#else
	const bool debug = false;
#endif
	bool log = false;
	bool video_test = false;
	bool ready = false;
	bool direct = false;

	std::string menu_title = "D2GL";
	std::string version_str = "1.3.3";
	std::string ini_file = "d2gl.ini";
	std::string mpq_file = "d2gl.mpq";
	std::string log_file = "d2gl.log";
	std::string mxl_ver = "{mxl.version}";

	Api api = Api::Glide;
	std::unique_ptr<Context> context;
	std::string gl_ver_str = "";
	bool vsync = true;
	uint32_t frame_latency = 1;
	bool d2fps_mod = false;

	GLCaps gl_caps;
	glm::vec<2, uint8_t> gl_ver = { 4, 6 };
	bool use_compute_shader = false;

	HMODULE hmodule = 0;
	WNDPROC wndproc = 0;
	HWND hwnd = 0;
	HDC hdc = 0;
	std::string dlls_early = "";
	std::string dlls_late = "";

	struct Window {
		DWORD style = 0;
		glm::ivec2 position = { 0, 0 };
		glm::uvec2 size = { 800, 600 };
		glm::uvec2 size_save = { 800, 600 };
		bool fullscreen = false;
		bool auto_minimize = false;
		bool centered = true;
		bool dark_mode = true;
		bool resized = false;
	} window;

	struct {
		glm::ivec2 offset = { 0, 0 };
		glm::uvec2 size = { 800, 600 };
		glm::vec2 scale = { 1.0f, 1.0f };
		glm::bvec2 stretched = { false, false };
	} viewport;

	struct {
		uint32_t bpp = 8;
		glm::uvec2 size = { 640, 480 };
		glm::uvec2 custom_size = { 0, 0 };
		GameScreen screen = GameScreen::Movie;
		DrawStage draw_stage = DrawStage::World;
		uint32_t internal_scale = 2; // glide: game buffer rendered at size * internal_scale
		uint8_t draw_class = 1; // sprite filter class: 1 sprite, 2 ground, 3 wall, 4 shadow
		bool anchor_valid = false; // draw_anchor holds the foot point of the sprite being drawn
		int wall_orientation = 0; // DT1 orientation of the wall tile being drawn (0: none)
		int roof_height = 0;      // DT1 roof height of the roof tile being drawn (game px)
		bool faded_wall = false; // perspective: a wall D2 wanted see-through, drawn solid with a hole around the player
		bool tile_animated = false; // the floor tile being drawn is animated (water, lava)
		glm::vec2 cursor_shift = { 0.0f, 0.0f }; // perspective: real pointer minus the mouse position the game sees
		glm::vec4 wall_box = { 1e9f, 1e9f, -1e9f, -1e9f }; // drawn bbox of that tile (game px)
		glm::ivec2 draw_anchor = { 0, 0 };
		glm::vec2 draw_motion = { 0.0f, 0.0f }; // TAA: screen motion of the drawn unit since the last frame (0: static world)
		glm::uvec2 tex_size = { 1024, 512 };
		glm::vec2 tex_scale = { 1.0f, 1.0f };
	} game;

	struct {
		bool locked = false;
		glm::vec2 scale = { 1.0f, 1.0f };
		glm::vec2 unscale = { 1.0f, 1.0f };
		bool unlock = false;
	} cursor;

	Select<glm::uvec2> resolutions = {};
	glm::ivec4 desktop_resolution = { 0, 0, 0, 0 };

	struct ForegroundFPS {
		bool active = false;
		Range<int> range = { 60, 25, 240 };
	} foreground_fps;

	struct BackgroundFPS {
		bool active = true;
		Range<int> range = { 25, 25, 60 };
	} background_fps;

	struct {
		Select<std::string> presets = {};
		std::string preset = "bilinear.slangp";
		int selected = 0;
	} shader;

	Select<int> lut = {};

	struct {
		bool active = true;
		Select<int> presets = { 2, { { "Low", 0 }, { "Medium", 1 }, { "High", 2 } } };
	} fxaa;

	struct {
		bool active = true;
		Range<float> strength = { 0.979f, 0.1f, 3.0f };
		Range<float> clamp = { 0.035f, 0.0f, 1.0f };
		Range<float> radius = { 0.184f, 0.0f, 6.0f };
	} sharpen;

	struct {
		bool active = true;
		Range<float> strength = { 0.377f, 0.0f, 1.0f };
		Range<float> sigma = { 0.245f, 0.02f, 0.5f };
		bool steer = true; // steering kernel regression instead of xBR + bilateral
	} sprite_filter;

	bool hd2d = true; // master switch of everything on the HD-2D tab, for quick before/after
	Range<int> fx_scale = { 67, 25, 100 }; // % of the render size the costly effects (3D shadows, ray tracing) are worked out at

	struct { // perspective camera over the world (glide): vertices projected from their fake 3D position
		bool active = true;
		Range<float> strength = { 0.169f, 0.05f, 0.35f }; // 1000 / camera distance (game px)
		Range<float> tilt = { -0.211f, -0.9f, 0.9f };       // + more top-down: tall things lean more, depth converges less
		Range<float> zoom = { 0.998f, 0.9f, 1.4f };        // 1 = the flat game's scale at the player
		bool fill = false; // zoom in until the corners hold ground (not needed while the game draws past its view, 1.13c)
	} persp;

	struct { // camera life (perspective camera): trails the player a little, leans in during fights
		bool active = false;
		Range<float> lag = { 24.0f, 2.0f, 24.0f };         // how far it trails (game px)
		Range<float> fight_zoom = { 0.0f, 0.0f, 0.15f }; // extra zoom while spells fly around the player
		glm::vec2 offset = { 0.0f, 0.0f }; // runtime: lag offset (game px, y down)
		float zoom = 1.0f;                 // runtime: fight zoom factor
		float fight = 0.0f;                // runtime: fight level 0..1 (lighting pass)
	} cam_life;

	struct { // parallax occlusion of floor and wall bumps under the perspective camera (lighting pass)
		bool active = true;
		Range<float> depth = { 17.518f, 2.0f, 32.0f }; // bump depth (game px)
	} pom;

	struct { // tilt-shift depth of field on the lit world (needs TAA: runs on its resolved frame)
		bool active = true;
		Range<float> blur = { 2.159f, 0.5f, 8.0f };     // max blur radius (game px)
		Range<float> focus = { 204.884f, 0.0f, 300.0f }; // depth around the player kept sharp (game px)
	} dof;

	struct { // temporal anti-aliasing of the lit world (glide): jittered frames blended along camera and unit motion
		bool active = true;
		Range<float> blend = { 0.195f, 0.04f, 0.5f }; // weight of the current frame
	} taa;

	struct { // NVIDIA DLSS (glide, HD-2D) through the 64-bit helper d2rt.exe; players supply NVIDIA's DLLs. Takes TAA's place.
		Select<int> mode = { 0, { { "Off", 0 }, { "DLAA", 1 } } };
		bool nr = false; // DLSS 5 neural rendering (unofficial: nvngx_dlssnr.dll, RTX 50 officially)
		Range<float> nr_strength = { 1.17f, 0.0f, 2.0f };  // how much of the model's picture is used
		Range<float> nr_colour = { 1.0f, 0.0f, 1.0f };    // 0: its light only, 1: its colour too
		Range<float> nr_guard = { 4.872f, 1.0f, 8.0f };     // cap on how much brighter it may make a pixel
		Select<int> nr_style = { 1, { { "Default", 0 }, { "Natural", 1 }, { "Cinematic", 2 } } };
		Select<int> nr_preset = { 2, { { "Default", 0 }, { "1", 1 }, { "2", 2 }, { "3", 3 } } };
		Range<float> nr_intensity = { 1.532f, 0.0f, 2.0f };
		Range<float> nr_structure = { 1.84f, 0.0f, 2.0f }; // local structure strength
		Range<float> nr_tone = { 1.989f, 0.0f, 2.0f };      // local tone strength
		Range<int> nr_scale = { 77, 50, 100 };            // the model's working resolution (%): its cost grows with pixels
	} dlss;

	struct { // ray tracing (glide, HD-2D, needs 3D Depth) through d2rt.exe: DXR inline rays against the height buffer's 3D
		bool active = true;
		Select<int> detail = { 0, { { "Fine", 1 }, { "Normal", 2 }, { "Coarse", 4 } } }; // scene grid cell, effects px
		bool shadows = false; // light shadows (in the height-buffer traced ones' place)
		Range<int> shadow_rays = { 2, 1, 4 };
		bool ao = true;
		Range<float> ao_strength = { 1.0f, 0.0f, 1.0f };
		Range<float> ao_radius = { 128.0f, 8.0f, 128.0f }; // game px
		Range<int> ao_rays = { 2, 1, 8 };
		bool gi = true; // one bounce of the game's image, lights and glow
		Range<float> gi_strength = { 2.441f, 0.0f, 3.0f };
		Range<float> gi_reach = { 286.298f, 32.0f, 480.0f }; // game px
		Range<int> gi_rays = { 3, 1, 8 };
		bool refl = true; // floors
		Range<float> refl_strength = { 0.537f, 0.0f, 1.0f };
		Range<float> refl_length = { 318.553f, 32.0f, 600.0f }; // game px
		Range<float> refl_gloss = { 0.064f, 0.0f, 0.5f };       // 0 mirror .. rough
		Range<float> accumulation = { 0.434f, 0.05f, 1.0f };   // weight of each new frame (lower = smoother, more trailing)
	} rt;

	struct {
		bool active = true;
		Range<float> intensity = { 0.66f, 0.0f, 4.0f };
		Range<float> radius = { -0.128f, -2.0f, 2.0f };
		Range<float> darkness = { 0.362f, 0.0f, 2.0f };
		Range<float> effects = { 0.87f, 0.1f, 1.0f }; // brightness of additive effects (spells)
		Range<float> relief = { 1.26f, 0.0f, 3.0f };  // floor bumps under point lights (normals from brightness)
		Range<float> relief_objects = { 1.06f, 0.0f, 3.0f }; // the same for walls and characters
		Range<float> smoothing = { 0.645f, 0.0f, 0.97f };
	} lighting;

	struct { // ambient occlusion (needs Dynamic Lighting): contact shading below walls and props, cavity shading in cracks
		bool active = true;
		Range<float> strength = { 0.43f, 0.0f, 1.0f };
		Range<float> contact = { 0.35f, 0.0f, 1.0f };         // darkness right at a wall's or prop's base
		Range<float> contact_length = { 24.0f, 4.0f, 48.0f }; // how far it reaches onto the floor, game px
		Range<float> cavity = { 0.6f, 0.0f, 1.0f };          // darkness of cracks and mortar
		Range<float> cavity_radius = { 4.1f, 1.0f, 6.0f };    // crack width picked up, game px
		Range<float> blur = { 1.9f, 0.0f, 4.0f };             // softens both, game px
	} ao;

	struct { // bounced light (needs Dynamic Lighting): lit surfaces throw some light, tinted by their color, around them
		bool active = true;
		Range<float> strength = { 1.64f, 0.0f, 2.0f };
		Range<float> reach = { 2.0f, 1.0f, 4.0f }; // in light radii
	} gi;

	struct { // wet floors while it rains (needs Dynamic Lighting): darker ground, lights reflected in it
		bool active = true;
		Range<float> darken = { 0.0f, 0.0f, 0.8f };
		Range<float> reflections = { 0.41f, 0.0f, 3.0f };
		Range<float> length = { 0.61f, 0.3f, 3.0f }; // reflection streak length
	} wet;

	struct { // fake depth: per-pixel height above the ground from sprite feet and wall base lines (glide only)
		bool active = true; // 3D point lights; Light Shadows then trace every light through the height buffer
		Range<float> lights = { 16.0f, 1.0f, 48.0f };    // how many of the strongest lights trace shadows
		Range<float> thickness = { 19.0f, 4.0f, 96.0f }; // how deep a sprite is assumed to be (walls x3), game px
		Range<float> fog = { 0.89f, 0.0f, 1.0f };        // depth darkening: further up the screen = further away = darker
		bool debug = false; // show the height buffer
	} depth;

	struct { // ground mist: a ray-marched cloud layer at the far edges; anything taller than it sticks out
		bool active = true;
		Range<float> density = { 0.02f, 0.0f, 2.0f };
		Range<float> height = { 96.0f, 8.0f, 96.0f }; // layer thickness, game px
		Range<float> start = { 0.31f, 0.0f, 1.0f };   // where it begins: 0 screen center, 1 the far edge
	} fog;

	struct { // act colors (needs Dynamic Lighting): mist and haze take each act's air color; caves get thicker mist
		bool active = true;
		Range<float> strength = { 0.66f, 0.0f, 1.0f };
		Range<float> cave_mist = { 0.86f, 0.0f, 1.0f }; // indoors: denser mist reaching further in
	} air;

	struct { // rounded characters (needs Dynamic Lighting): sprite outlines shaded as rounded bodies
		bool active = true;
		Range<float> strength = { 1.16f, 0.0f, 3.0f };
		Range<float> reach = { 6.5f, 2.0f, 16.0f }; // game px from the outline
	} round;

	struct { // light shafts (needs 3D Depth): air lit by lights and the sun, cut by walls and characters
		bool active = true;
		Range<float> strength = { 0.16f, 0.0f, 2.0f };
		Range<float> sun = { 0.18f, 0.0f, 1.0f };
	} shafts;

	struct { // floating particles (needs 3D Depth): dust and sparks in the light, fireflies outdoors at night
		bool active = true;
		Range<float> density = { 0.64f, 0.0f, 1.0f };
		Range<float> brightness = { 0.67f, 0.0f, 3.0f };
		Range<float> fireflies = { 1.0f, 0.0f, 1.0f };
	} particles;

	struct { // the player's own light (needs Dynamic Lighting): a point light carried by the player; casts shadows
		bool active = false;
		Range<float> strength = { 0.712f, 0.0f, 2.0f };
		Range<float> radius = { 318.766f, 80.0f, 500.0f }; // game px
	} player_light;

	struct { // water (needs 3D Depth): ripples, reflections and highlights on animated water tiles
		bool active = true;
		Range<float> strength = { 1.63f, 0.0f, 2.0f };
		Range<float> size = { 25.0f, 4.0f, 40.0f }; // ripple size, game px
		Range<float> speed = { 0.63f, 0.0f, 2.0f };
	} water;

	struct { // light bloom (needs Dynamic Lighting): glowing things bleed soft light around them, lights glow in the mist
		bool active = true;
		Range<float> strength = { 0.06f, 0.0f, 2.0f };
		Range<float> radius = { 0.03f, 0.0f, 2.0f }; // extra mips: each doubles the spread
		Range<float> halos = { 2.05f, 0.0f, 3.0f };  // lights glowing in the ground mist
	} glow;

	struct { // sun/moon outdoors (needs 3D Depth): directional light with traced shadows, drifting cloud shadows
		bool active = false;
		Range<float> strength = { 0.68f, 0.0f, 1.0f };
		Range<float> direction = { 165.83f, 0.0f, 360.0f }; // where it shines from, degrees: 0 right, 90 behind, 270 front
		Range<float> elevation = { 45.192f, 15.0f, 75.0f };  // degrees above the horizon: lower = longer shadows
		Range<float> clouds = { 0.0f, 0.0f, 1.0f };
	} sun;

	struct { // distance haze (needs Dynamic Lighting): further away fades toward the air's color
		bool active = true;
		Range<float> strength = { 0.22f, 0.0f, 1.0f };
		Range<float> start = { 0.74f, 0.0f, 1.0f }; // 0 bottom of the screen, 1 top
	} haze;

	struct { // rim light on characters (needs Dynamic Lighting)
		bool active = true;
		Range<float> strength = { 0.24f, 0.0f, 2.0f };
		Range<float> width = { 3.2f, 0.5f, 4.0f }; // game px
	} rim;

	struct { // ambient occlusion from the 3D depth (needs 3D Depth)
		bool active = true;
		Range<float> strength = { 0.53f, 0.0f, 1.0f };
		Range<float> radius = { 25.0f, 4.0f, 48.0f }; // game px
	} ssao;

	struct { // screen-space reflections on the floor (needs 3D Depth)
		bool active = true;
		Range<float> strength = { 1.62f, 0.0f, 2.0f };
		Range<float> gloss = { 0.06f, 0.0f, 1.0f }; // dry floors (wet ones mirror)
	} ssr;

	struct { // specular highlights of point lights on bumps (needs 3D Depth)
		bool active = true;
		Range<float> strength = { 2.0f, 0.0f, 2.0f };
		Range<float> shininess = { 77.0f, 4.0f, 96.0f };
	} specular;

	struct {
		bool active = true;
		bool hide_d2 = true; // drop D2's skewed sprite shadows while light shadows are on
		Range<float> strength = { 0.92f, 0.0f, 1.0f };
		Range<float> softness = { 6.1f, 0.0f, 30.0f };    // light size in game px (penumbra)
		Range<float> length = { 4.7f, 0.5f, 8.0f };       // max shadow length, in caster heights
		Range<float> reach = { 1.3f, 1.0f, 8.0f };        // how far shadows read, in light radii
		Range<float> contact = { 0.54f, 0.0f, 1.0f };      // soft blob under each character's feet
		Range<float> height = { 119.0f, 20.0f, 200.0f };   // light height (game px) when it isn't standing on a sprite
	} shadows;

	struct {
		bool active = true; // blend unit animation frames into each other between game ticks
	} anim_interp;

	struct {
		bool active = false;
		Range<float> exposure = { 1.176f, 1.0f, 2.0f };
		Range<float> gamma = { 0.72f, 0.5f, 1.2f };
	} bloom;

	struct {
		bool active = false;
		Range<float> scale = { 1.0f, 0.8f, 1.2f };
		bool apply_filters = false;
	} hd_text;

	bool hd_cursor = false;
	bool motion_prediction = false;
	bool skip_intro = false;
	bool no_pickup = false;
	bool show_item_quantity = false;
	bool show_monster_res = false;
	bool show_fps = false;

	struct {
		bool active = false;
		bool centered = false;
	} hd_orbs;

	struct {
		bool active = false;
		bool available = true;
		bool text_over = true;
		Range<int> width = { 200, 200, 300 };
		Range<int> height = { 140, 100, 200 };
	} mini_map;

#ifdef _DEBUG
	int var[10] = { 0 };
#endif
#ifdef _HDTEXT
	struct {
		Select<int> fonts = {};
		Range<float> size = { 10.0f, 5.0f, 40.0f };
		Range<float> weight = { 1.0f, 0.5f, 1.5f };
		Range<float> letter_spacing = { 0.0f, -1.0f, 1.0f };
		Range<float> line_height = { 1.0f, 0.0f, 3.0f };
		Range<float> shadow_intensity = { 0.35f, 0.0f, 1.0f };
		Range<float> offset_x = { 0.0f, -10.0f, 10.0f };
		Range<float> offset_y = { 0.0f, -10.0f, 10.0f };
		Range<float> symbol_offset = { 0.0f, -5.0f, 5.0f };
		bool show_sample = false;
	} hdt;
#endif
};
// clang-format on

extern D2GLApp App;

// Perspective camera (see the game vertex shader). p: { distance D (game px, 0 off), screen center x, upward shift
// that keeps the player centred, game height }; k: { height nearness kh, depth nearness ky, zoom }. Before the zoom
// the scale is 1 at the top edge and grows toward the camera; the zoom is relative to the scale at the player.
struct PerspCam { glm::vec4 p, k; };

// Screen point (game px, y down) -> the flat-layout ground point under it (what the game picks and walks to).
inline glm::vec2 perspScreenToGround(glm::vec2 s, const PerspCam& cam)
{
	const glm::vec4 pp = cam.p, k = cam.k;
	const glm::vec2 C = { pp.y, pp.w * 0.5f };
	s = C + (s - glm::vec2(k.w, 0.0f) - C) / k.z;
	const float D = pp.x, A = s.y + pp.z;
	const float Y = A * D / (D + k.y * A);
	const float f = D / (D - k.y * Y);
	return { pp.y + (s.x - pp.y) / f, Y };
}
inline PerspCam perspCamera(glm::vec2 gs)
{
	if (!App.persp.active || App.game.screen != GameScreen::InGame)
		return { glm::vec4(0.0f), { 0.0f, 0.0f, 1.0f, 0.0f } };
	const float t = App.persp.tilt.value; // ponytail: a blend of D2's own 5:4 mix, not a true re-pitched camera (the art is pre-rendered)
	const float kh = 2.2360680f * (1.0f + t), ky = 1.7888544f * (1.0f - 0.6f * t);
	const float D = 1000.0f / App.persp.strength.value, cy = gs.y * 0.5f, fc = D / (D - ky * cy);
	const bool life = App.cam_life.active;
	PerspCam cam = { { D, gs.x * 0.5f, cy * (fc - 1.0f), gs.y }, { kh, ky, App.persp.zoom.value * (life ? App.cam_life.zoom : 1.0f) / fc, 0.0f } };
	if (App.persp.fill) { // far rows are narrower than the screen: zoom in until the corners (plus the lag margin) hold ground
		const float m = life ? App.cam_life.lag.value : 0.0f;
		for (int i = 0; i < 60; i++) {
			bool ok = true;
			for (const glm::vec2 c : { glm::vec2(-m, -m), glm::vec2(gs.x + m, -m), glm::vec2(-m, gs.y + m), glm::vec2(gs.x + m, gs.y + m) }) {
				const glm::vec2 g = perspScreenToGround(c, cam);
				ok = ok && g.x >= 0.0f && g.x <= gs.x && g.y >= 0.0f && g.y <= gs.y;
			}
			if (ok)
				break;
			cam.k.z *= 1.01f;
		}
	}
	if (life) { // x moves the image after the zoom (k.w), y through the upward shift
		cam.k.w = App.cam_life.offset.x;
		cam.p.z -= App.cam_life.offset.y / cam.k.z;
	}
	return cam;
}


// HD-2D master switch: off parks every effect without touching its saved setting, on brings them back.
inline void applyHD2D()
{
	static bool parked = false;
	static bool saved[8] = {};
	bool* flags[8] = { &App.sprite_filter.active, &App.taa.active, &App.anim_interp.active, &App.lighting.active, &App.depth.active, &App.persp.active, &App.dof.active, &App.pom.active };
	if (!App.hd2d && !parked) {
		for (int i = 0; i < 8; i++) {
			saved[i] = *flags[i];
			*flags[i] = false;
		}
		parked = true;
	} else if (App.hd2d && parked) {
		for (int i = 0; i < 8; i++)
			*flags[i] = saved[i];
		parked = false;
	}
}

void dllAttach(HMODULE hmodule);
void dllDetach();

constexpr inline bool ISGLIDE3X()
{
#ifdef GLIDE3X_EXPORTS
	return true;
#else
	return false;
#endif
}

// Game framebuffer multiplier (glide only).
inline uint32_t RENDERSCALE() { return ISGLIDE3X() ? App.game.internal_scale : 1; }

// NVIDIA DLSS on (HD-2D only): it takes TAA's place, with the same jittered frames and motion.
inline bool DLSSON() { return ISGLIDE3X() && App.hd2d && (App.dlss.mode.selected > 0 || App.dlss.nr); }
inline bool TEMPORAL() { return App.taa.active || DLSSON(); }
inline bool RTON() { return ISGLIDE3X() && App.hd2d && App.rt.active && App.depth.active; }

constexpr inline float FLOATVAL(float glide3x, float ddraw)
{
#ifdef GLIDE3X_EXPORTS
	return glide3x;
#else
	return ddraw;
#endif
}

constexpr inline bool ISHDTEXT()
{
#ifdef _HDTEXT
	return true;
#else
	return false;
#endif
}

}