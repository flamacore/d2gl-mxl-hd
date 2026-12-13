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

#include "pch.h"
#include "ini.h"
#include "helpers.h"

namespace d2gl::option {

#define boolString(a) (a ? "true" : "false")

bool getValue(LPCSTR section, LPCSTR key, LPSTR return_string, DWORD size)
{
	return GetPrivateProfileStringA(section, key, "", return_string, size, App.ini_file.c_str()) > 0;
}

bool getBool(LPCSTR section, LPCSTR key, bool def)
{
	char value[10];
	if (getValue(section, key, value, 10))
		return (std::string(value) == "true" || std::string(value) == "1");

	return def;
}

int getInt(LPCSTR section, LPCSTR key, int def, int min, int max)
{
	char value[10] = { 0 };
	if (getValue(section, key, value, 10)) {
		int ret = def;
		try {
			ret = std::atoi(value);
		} catch (const std::invalid_argument& e) {}

		if (ret < min)
			return min;
		if (ret > max)
			return max;

		return ret;
	}
	return def;
}

float getFloat(LPCSTR section, LPCSTR key, Range<float> val)
{
	char value[10] = { 0 };
	if (getValue(section, key, value, 10)) {
		float ret = val.value;
		try {
			ret = std::stof(value);
		} catch (const std::invalid_argument& e) {}

		if (ret < val.min)
			return val.min;
		if (ret > val.max)
			return val.max;

		return ret;
	}
	return val.value;
}

std::string getString(LPCSTR section, LPCSTR key, const std::string& def)
{
	char value[200] = { 0 };
	if (getValue(section, key, value, 200)) {
		return std::string(value);
	}
	return def;
}

bool saveValue(LPCSTR section, LPCSTR key, LPCSTR value_string)
{
	return WritePrivateProfileStringA(section, key, value_string, App.ini_file.c_str()) > 0;
}

bool saveBool(LPCSTR section, LPCSTR key, bool val)
{
	char value[10] = { 0 };
	sprintf_s(value, "%s", (val ? "true" : "false"));
	return saveValue(section, key, value);
}

bool saveInt(LPCSTR section, LPCSTR key, int val)
{
	char value[10] = { 0 };
	sprintf_s(value, "%d", val);
	return saveValue(section, key, value);
}

bool saveFloat(LPCSTR section, LPCSTR key, float val)
{
	char value[10] = { 0 };
	sprintf_s(value, "%.3f", val);
	return saveValue(section, key, value);
}

bool saveString(LPCSTR section, LPCSTR key, const std::string& val)
{
	return saveValue(section, key, val.c_str());
}

void saveIni()
{
	static char buf[16384] = { 0 }; // the Graphic section alone formats to ~7 KB; sprintf_s aborts on overflow
	std::ofstream out_file;
	out_file.open(App.ini_file);

	static const char* screen_setting =
		"; ==== D2GL Configs ====\n\n"
		"; Recommended: (ctrl+O) opens in-game option menu.\n"
		"; All settings except \"Other\" section can be changed there.\n\n\n"
		"[Screen]\n\n"
		"; Game will run in fullscreen window.\n"
		"; Window size (window_width/window_height) will be ignored.\n"
		"fullscreen=%s\n\n"
		"; Window size.\n"
		"window_width=%d\n"
		"window_height=%d\n\n"
		"; Always centered window on launch.\n"
		"; Window position (window_posx/window_posy) will be ignored.\n"
		"centered_window=%s\n\n"
		"; Window position.\n"
		"window_posx=%d\n"
		"window_posy=%d\n\n"
		"; Unlock Cursor (cursor will not locked within window).\n"
		"unlock_cursor=%s\n\n"
		"; Auto minimize when lose focus while in fullscreen.\n"
		"auto_minimize=%s\n\n"
		"; Dark style window title bar.\n"
		"dark_mode=%s\n\n"
		"; Vertical synchronization.\n"
		"; Game fps adapt screen refresh rate (might have input lag).\n"
		"vsync=%s\n\n"
		"; Max Foreground FPS (if vsync is on this will be ignored).\n"
		"; Limit maximum fps when game window is focused(active) (vsync must be disabled).\n"
		"foreground_fps=%s\n"
		"foreground_fps_value=%d\n\n"
		"; Max Background FPS.\n"
		"; Limit maximum fps when game window is in background(inactive).\n"
		"background_fps=%s\n"
		"background_fps_value=%d\n\n\n";

	sprintf_s(buf, screen_setting,
		boolString(App.window.fullscreen),
		App.window.size.x,
		App.window.size.y,
		boolString(App.window.centered),
		App.window.position.x,
		App.window.position.y,
		boolString(App.cursor.unlock),
		boolString(App.window.auto_minimize),
		boolString(App.window.dark_mode),
		boolString(App.vsync),
		boolString(App.foreground_fps.active),
		App.foreground_fps.range.value,
		boolString(App.background_fps.active),
		App.background_fps.range.value);
	out_file << buf;

	static const char* graphic_setting =
		"[Graphic]\n\n"
		"; Upscale shader.\n"
		"; RetroArch's slang shader preset files (.slangp).\n"
		"shader_preset=%s\n\n"
		"; Color grading (LUT) (only available in glide mode).\n"
		"; Set one of 1-%d predefined luts. 0 = game default.\n"
		"lut=%d\n\n"
		"; Luma sharpen.\n"
		"sharpen=%s\n"
		"sharpen_strength=%.3f\n"
		"sharpen_clamp=%.3f\n"
		"sharpen_radius=%.3f\n\n"
		"; Internal scaling multiplier 1-4 (glide only, restart required).\n"
		"; Sprites are reconstructed at this resolution; pair with a simple shader_preset (bilinear).\n"
		"internal_scale=%d\n\n"
		"; Sprite filter: edge-preserving per-sprite denoise (floors strongest, UI untouched).\n"
		"; sigma: color difference treated as grit (higher = smoother, softer edges).\n"
		"sprite_filter=%s\n"
		"sprite_filter_strength=%.3f\n"
		"sprite_filter_sigma=%.3f\n"
		"sprite_filter_steer=%s\n\n"
		"; hd2d: master switch of the HD-2D tab (false parks all of it, settings kept).\n"
		"hd2d=%s\n"
		"; fx_scale: resolution of the costly effects (3D light shadows, ray tracing), 25-100 %% of the render size.\n"
		"fx_scale=%d\n"
		"; persp: perspective camera over the world; persp_strength: 0.05-0.35 (1000 / camera distance in game px);\n"
		"; persp_tilt: -0.9-0.9 (+ more top-down); persp_zoom: 0.9-1.4 (1 = flat game scale at the player).\n"
		"persp=%s\n"
		"persp_strength=%.3f\n"
		"persp_tilt=%.3f\n"
		"persp_zoom=%.3f\n"
		"; persp_fill: zoom in until the corners always hold ground (rarely needed: the game draws past its view).\n"
		"persp_fill=%s\n"
		"; pom: parallax occlusion of floor and wall bumps (needs persp); pom_depth: 2-32 game px.\n"
		"pom=%s\n"
		"pom_depth=%.3f\n"
		"; dof: tilt-shift depth of field (needs taa); dof_blur: 0.5-8 game px; dof_focus: 0-300 game px kept sharp.\n"
		"dof=%s\n"
		"dof_blur=%.3f\n"
		"dof_focus=%.3f\n"
		"taa=%s\n"
		"taa_blend=%.3f\n"
		"; dlss: NVIDIA DLSS in TAA's place: 0 off, 1 DLAA. Needs d2rt.exe and NVIDIA's nvngx_dlss.dll in the game folder.\n"
		"dlss=%d\n"
		"; dlss5: unofficial DLSS 5 neural rendering on top (NVIDIA's nvngx_dlssnr.dll in the game folder; RTX 50 officially).\n"
		"; dlss5_strength: 0-2, dlss5_colour: 0-1, dlss5_guard: 1-8, dlss5_style: 0-2, dlss5_preset: 0-3,\n"
		"; dlss5_intensity/structure/tone: 0-2, dlss5_scale: 50-100 (%% of the render size the model works at).\n"
		"dlss5=%s\n"
		"dlss5_strength=%.3f\n"
		"dlss5_colour=%.3f\n"
		"dlss5_guard=%.3f\n"
		"dlss5_style=%d\n"
		"dlss5_preset=%d\n"
		"dlss5_intensity=%.3f\n"
		"dlss5_structure=%.3f\n"
		"dlss5_tone=%.3f\n"
		"dlss5_scale=%d\n"
		"; rt: ray-traced lighting (needs depth; DXR GPU, d2rt.exe in the game folder). rt_detail: 1 fine, 2 normal, 4 coarse.\n"
		"; rays per pixel: 1-4 (shadows), 1-8 (ao, gi). radius/reach/length: game px. rt_accumulation: 0.05-1 (new frame weight).\n"
		"rt=%s\n"
		"rt_detail=%d\n"
		"rt_shadows=%s\n"
		"rt_shadow_rays=%d\n"
		"rt_ao=%s\n"
		"rt_ao_strength=%.3f\n"
		"rt_ao_radius=%.3f\n"
		"rt_ao_rays=%d\n"
		"rt_gi=%s\n"
		"rt_gi_strength=%.3f\n"
		"rt_gi_reach=%.3f\n"
		"rt_gi_rays=%d\n"
		"rt_reflections=%s\n"
		"rt_refl_strength=%.3f\n"
		"rt_refl_length=%.3f\n"
		"rt_refl_gloss=%.3f\n"
		"rt_accumulation=%.3f\n\n"
		"; Dynamic lighting: glowing effects (spells, fire, auras) light the scene (glide only).\n"
		"; radius: -2 (tight) to 2 (wide).\n"
		"lighting=%s\n"
		"lighting_intensity=%.3f\n"
		"lighting_radius=%.3f\n"
		"; darkness: 0-2, darkens the game's own image while lighting is on (glowing things stay bright).\n"
		"lighting_darkness=%.3f\n"
		"; smoothing: 0-0.97, per-frame lerp toward new light (higher = calmer flicker, slower response).\n"
		"lighting_smoothing=%.3f\n"
		"; effects: 0.1-1, brightness of spells and other glowing effects (sprite and the light they cast).\n"
		"lighting_effects=%.2f\n"
		"; relief: 0-3, bumps on floors under point lights (normals derived from tile brightness); relief_objects: walls and characters.\n"
		"lighting_relief=%.2f\n"
		"lighting_relief_objects=%.2f\n"
		"; Ambient occlusion (needs lighting): contact shading below walls and props, cavity shading in cracks.\n"
		"; strength/contact/cavity: 0-1, contact_length: 4-48 game px, cavity_radius: 1-6 game px, blur: 0-4 game px.\n"
		"ao=%s\n"
		"ao_strength=%.2f\n"
		"ao_contact=%.2f\n"
		"ao_contact_length=%.0f\n"
		"ao_cavity=%.2f\n"
		"ao_cavity_radius=%.1f\n"
		"ao_blur=%.1f\n"
		"; Bounced light (needs lighting): lit surfaces light their surroundings, tinted by their color. strength: 0-2, reach: 1-4 light radii.\n"
		"gi=%s\n"
		"gi_strength=%.2f\n"
		"gi_reach=%.1f\n"
		"; Wet floors while it rains (needs lighting). darken: 0-0.8, reflections: 0-3, length: 0.3-3.\n"
		"wet=%s\n"
		"wet_darken=%.2f\n"
		"wet_reflections=%.2f\n"
		"wet_length=%.2f\n"
		"; Fake depth (needs lighting): 3D point lights; light shadows then trace every light through a height buffer.\n"
		"; depth_shadow_lights: 1-48 strongest lights, depth_thickness: 4-96 game px (sprite depth, walls x3), depth_fog: 0-1.\n"
		"depth=%s\n"
		"depth_shadow_lights=%.0f\n"
		"depth_thickness=%.0f\n"
		"depth_fog=%.2f\n"
		"; Ground mist at the far edges. fog_density: 0-2, fog_height: 8-96 game px, fog_start: 0-1 (screen center to far edge).\n"
		"fog=%s\n"
		"fog_density=%.2f\n"
		"fog_height=%.0f\n"
		"fog_start=%.2f\n"
		"; Light bloom (needs lighting): glow around spells and fire. strength: 0-2, radius: 0-2, halos: 0-3 (lights glowing in the mist).\n"
		"glow=%s\n"
		"glow_strength=%.2f\n"
		"glow_radius=%.2f\n"
		"glow_halos=%.2f\n"
		"; Sun/moon outdoors (needs depth): direction 0-360 degrees (0 right, 90 behind), elevation 15-75 degrees, clouds: 0-1.\n"
		"sun=%s\n"
		"sun_strength=%.2f\n"
		"sun_direction=%.0f\n"
		"sun_elevation=%.0f\n"
		"sun_clouds=%.2f\n"
		"; Distance haze (needs lighting). strength: 0-1, start: 0-1 (bottom to top of the screen).\n"
		"haze=%s\n"
		"haze_strength=%.2f\n"
		"haze_start=%.2f\n"
		"; Rim light on characters (needs lighting). strength: 0-2, width: 0.5-4 game px.\n"
		"rim=%s\n"
		"rim_strength=%.2f\n"
		"rim_width=%.1f\n"
		"; Depth ambient occlusion (needs depth). strength: 0-1, radius: 4-48 game px.\n"
		"ssao=%s\n"
		"ssao_strength=%.2f\n"
		"ssao_radius=%.0f\n"
		"; Floor reflections (needs depth). strength: 0-2, gloss: 0-1 (dry floors; wet ones mirror).\n"
		"ssr=%s\n"
		"ssr_strength=%.2f\n"
		"ssr_gloss=%.2f\n"
		"; Specular highlights (needs depth). strength: 0-2, shininess: 4-96.\n"
		"specular=%s\n"
		"specular_strength=%.2f\n"
		"specular_shininess=%.0f\n"
		"; Act colors (needs lighting): mist and haze take each act's air color. strength: 0-1, cave_mist: 0-1 (indoors: denser mist).\n"
		"air=%s\n"
		"air_strength=%.2f\n"
		"air_cave_mist=%.2f\n"
		"; Rounded characters (needs lighting). strength: 0-3, reach: 2-16 game px from the outline.\n"
		"round=%s\n"
		"round_strength=%.2f\n"
		"round_reach=%.1f\n"
		"; Light shafts (needs depth). strength: 0-2, sun: 0-1 (sun shafts outdoors).\n"
		"shafts=%s\n"
		"shafts_strength=%.2f\n"
		"shafts_sun=%.2f\n"
		"; Floating particles (needs depth). density: 0-1, brightness: 0-3, fireflies: 0-1.\n"
		"particles=%s\n"
		"particles_density=%.2f\n"
		"particles_brightness=%.2f\n"
		"particles_fireflies=%.2f\n"
		"; The player's own light (needs lighting), casts shadows. strength: 0-2, radius: 80-500 game px.\n"
		"player_light=%s\n"
		"player_light_strength=%.2f\n"
		"player_light_radius=%.0f\n"
		"; Water ripples and reflections (needs depth). strength: 0-2, size: 4-40 game px, speed: 0-2.\n"
		"water=%s\n"
		"water_strength=%.2f\n"
		"water_size=%.0f\n"
		"water_speed=%.2f\n"
		"; Camera life (needs persp): trails the player, zooms in during fights. lag: 2-24 game px, fight_zoom: 0-0.15.\n"
		"camera_life=%s\n"
		"camera_life_lag=%.0f\n"
		"camera_life_fight_zoom=%.3f\n"
		"; Shadows from the strongest lights. softness: light size in game px, height: light height in game px.\n"
		"shadows=%s\n"
		"shadows_strength=%.3f\n"
		"shadows_softness=%.1f\n"
		"shadows_height=%.0f\n"
		"; length: longest shadow in caster heights, reach: how far from a light shadows show (light radii).\n"
		"shadows_length=%.2f\n"
		"shadows_reach=%.2f\n"
		"shadows_hide_d2=%s\n"
		"; contact: 0-1, soft round shadow under each character's feet.\n"
		"shadows_contact=%.2f\n"
		"; Blend unit animation frames into each other between game ticks (glide only).\n"
		"anim_interp=%s\n\n"
		"; Fast approximate anti-aliasing (preset: 0-2).\n"
		"fxaa=%s\n"
		"fxaa_preset=%d\n\n"
		"; Bloom effect.\n"
		"bloom=%s\n"
		"bloom_exposure=%.3f\n"
		"bloom_gamma=%.3f\n\n"
		"; Stretch viewport to window size.\n"
		"stretched_horizontal=%s\n"
		"stretched_vertical=%s\n\n\n";

	sprintf_s(buf, graphic_setting,
		App.shader.preset.c_str(),
		App.lut.items.size() - 1,
		App.lut.selected,
		boolString(App.sharpen.active),
		App.sharpen.strength.value,
		App.sharpen.clamp.value,
		App.sharpen.radius.value,
		App.game.internal_scale,
		boolString(App.sprite_filter.active),
		App.sprite_filter.strength.value,
		App.sprite_filter.sigma.value,
		boolString(App.sprite_filter.steer),
		boolString(App.hd2d),
		App.fx_scale.value,
		boolString(App.persp.active),
		App.persp.strength.value,
		App.persp.tilt.value,
		App.persp.zoom.value,
		boolString(App.persp.fill),
		boolString(App.pom.active),
		App.pom.depth.value,
		boolString(App.dof.active),
		App.dof.blur.value,
		App.dof.focus.value,
		boolString(App.taa.active),
		App.taa.blend.value,
		App.dlss.mode.selected,
		boolString(App.dlss.nr),
		App.dlss.nr_strength.value,
		App.dlss.nr_colour.value,
		App.dlss.nr_guard.value,
		App.dlss.nr_style.selected,
		App.dlss.nr_preset.selected,
		App.dlss.nr_intensity.value,
		App.dlss.nr_structure.value,
		App.dlss.nr_tone.value,
		App.dlss.nr_scale.value,
		boolString(App.rt.active),
		App.rt.detail.items[App.rt.detail.selected].value,
		boolString(App.rt.shadows),
		App.rt.shadow_rays.value,
		boolString(App.rt.ao),
		App.rt.ao_strength.value,
		App.rt.ao_radius.value,
		App.rt.ao_rays.value,
		boolString(App.rt.gi),
		App.rt.gi_strength.value,
		App.rt.gi_reach.value,
		App.rt.gi_rays.value,
		boolString(App.rt.refl),
		App.rt.refl_strength.value,
		App.rt.refl_length.value,
		App.rt.refl_gloss.value,
		App.rt.accumulation.value,
		boolString(App.lighting.active),
		App.lighting.intensity.value,
		App.lighting.radius.value,
		App.lighting.darkness.value,
		App.lighting.smoothing.value,
		App.lighting.effects.value,
		App.lighting.relief.value,
		App.lighting.relief_objects.value,
		boolString(App.ao.active),
		App.ao.strength.value,
		App.ao.contact.value,
		App.ao.contact_length.value,
		App.ao.cavity.value,
		App.ao.cavity_radius.value,
		App.ao.blur.value,
		boolString(App.gi.active),
		App.gi.strength.value,
		App.gi.reach.value,
		boolString(App.wet.active),
		App.wet.darken.value,
		App.wet.reflections.value,
		App.wet.length.value,
		boolString(App.depth.active),
		App.depth.lights.value,
		App.depth.thickness.value,
		App.depth.fog.value,
		boolString(App.fog.active),
		App.fog.density.value,
		App.fog.height.value,
		App.fog.start.value,
		boolString(App.glow.active), App.glow.strength.value, App.glow.radius.value, App.glow.halos.value,
		boolString(App.sun.active), App.sun.strength.value, App.sun.direction.value, App.sun.elevation.value, App.sun.clouds.value,
		boolString(App.haze.active), App.haze.strength.value, App.haze.start.value,
		boolString(App.rim.active), App.rim.strength.value, App.rim.width.value,
		boolString(App.ssao.active), App.ssao.strength.value, App.ssao.radius.value,
		boolString(App.ssr.active), App.ssr.strength.value, App.ssr.gloss.value,
		boolString(App.specular.active), App.specular.strength.value, App.specular.shininess.value,
		boolString(App.air.active), App.air.strength.value, App.air.cave_mist.value,
		boolString(App.round.active), App.round.strength.value, App.round.reach.value,
		boolString(App.shafts.active), App.shafts.strength.value, App.shafts.sun.value,
		boolString(App.particles.active), App.particles.density.value, App.particles.brightness.value, App.particles.fireflies.value,
		boolString(App.player_light.active), App.player_light.strength.value, App.player_light.radius.value,
		boolString(App.water.active), App.water.strength.value, App.water.size.value, App.water.speed.value,
		boolString(App.cam_life.active), App.cam_life.lag.value, App.cam_life.fight_zoom.value,
		boolString(App.shadows.active),
		App.shadows.strength.value,
		App.shadows.softness.value,
		App.shadows.height.value,
		App.shadows.length.value,
		App.shadows.reach.value,
		boolString(App.shadows.hide_d2),
		App.shadows.contact.value,
		boolString(App.anim_interp.active),
		boolString(App.fxaa.active),
		App.fxaa.presets.selected,
		boolString(App.bloom.active),
		App.bloom.exposure.value,
		App.bloom.gamma.value,
		boolString(App.viewport.stretched.x),
		boolString(App.viewport.stretched.y));
	out_file << buf;

	static const char* feature_setting =
		"[Feature]\n\n"
		"; HD cursor in game & menu screen.\n"
		"hd_cursor=%s\n\n"
		"; HD in game text.\n"
		"hd_text=%s\n"
		"hd_text_scale=%.3f\n"
		"hd_text_apply_filters=%s\n\n"
		//"; HD life & mana orbs.\n"
		//"hd_orbs=%s\n"
		//"hd_orbs_centered=%s\n\n"
		"; Always on Minimap widget (only available in glide mode).\n"
		"mini_map=%s\n"
		"mini_map_text_over=%s\n"
		"mini_map_width=%d\n"
		"mini_map_height=%d\n\n"
		"; D2DX's Motion Prediction.\n"
		"motion_prediction=%s\n\n"
		"; Skip the Intro videos.\n"
		"skip_intro=%s\n\n"
		"; Auto /nopickup option on launch (exclude 1.09d).\n"
		"no_pickup=%s\n\n"
		"; Show item quantity on bottom left corner of icon.\n"
		"show_item_quantity=%s\n\n"
		"; Show monster resistances on hp bar.\n"
		"show_monster_res=%s\n\n"
		"; Show FPS Counter (bottom center).\n"
		"show_fps=%s\n\n\n";

	sprintf_s(buf, feature_setting,
		boolString(App.hd_cursor),
		boolString(App.hd_text.active),
		App.hd_text.scale.value,
		boolString(App.hd_text.apply_filters),
		// boolString(App.hd_orbs.active),
		// boolString(App.hd_orbs.centered),
		boolString(App.mini_map.active),
		boolString(App.mini_map.text_over),
		App.mini_map.width.value,
		App.mini_map.height.value,
		boolString(App.motion_prediction),
		boolString(App.skip_intro),
		boolString(App.no_pickup),
		boolString(App.show_item_quantity),
		boolString(App.show_monster_res),
		boolString(App.show_fps));
	out_file << buf;

	static const char* other_setting =
		"[Other]\n\n"
		"; Preferred OpenGL Version (must be 3.3 or between 4.0 to 4.6).\n"
		"gl_ver_major=%d\n"
		"gl_ver_minor=%d\n\n"
		"; Use compute shader (enabling this might be better on some gpu).\n"
		"use_compute_shader=%s\n\n"
		"; Frame Latency (how many frames cpu generate before rendering).\n"
		"; Set 1-5 (increasing this value notice less frame stutter but introduces more input lag).\n"
		"frame_latency=%d\n\n"
		"; Comma-delimited DLLs to load (early: right after attached).\n"
		"load_dlls_early=%s\n\n"
		"; Comma-delimited DLLs to load (late: right after window created).\n"
		"load_dlls_late=%s\n";

	sprintf_s(buf, other_setting,
		App.gl_ver.x,
		App.gl_ver.y,
		boolString(App.use_compute_shader),
		App.frame_latency,
		App.dlls_early.c_str(),
		App.dlls_late.c_str());
	out_file << buf;

	out_file.close();
}

void loadIni()
{
	App.ini_file = std::string(helpers::getCurrentDir() + App.ini_file);
	App.desktop_resolution = {
		GetSystemMetrics(SM_XVIRTUALSCREEN),
		GetSystemMetrics(SM_YVIRTUALSCREEN),
		GetSystemMetrics(SM_CXVIRTUALSCREEN),
		GetSystemMetrics(SM_CYVIRTUALSCREEN),
	};

	App.lut.items.push_back({ "Game Default" });
	for (int i = 1; i <= 14; i++) {
		char label[50] = { 0 };
		sprintf_s(label, 50, "Color #%d", i);
		App.lut.items.push_back({ label });
	}

	if (helpers::fileExists(App.ini_file)) {
		App.window.fullscreen = getBool("Screen", "fullscreen", App.window.fullscreen);
		App.window.auto_minimize = getBool("Screen", "auto_minimize", App.window.auto_minimize);
		App.window.dark_mode = getBool("Screen", "dark_mode", App.window.dark_mode);
		App.vsync = getBool("Screen", "vsync", App.vsync);
		App.cursor.unlock = getBool("Screen", "unlock_cursor", App.cursor.unlock);

		App.window.size.x = getInt("Screen", "window_width", App.window.size.x, 800, App.desktop_resolution.z);
		App.window.size.y = getInt("Screen", "window_height", App.window.size.y, 600, App.desktop_resolution.w);
		App.window.size_save = App.window.size;

		App.window.centered = getBool("Screen", "centered_window", App.window.centered);
		App.window.position.x = getInt("Screen", "window_posx", App.window.position.x, App.desktop_resolution.x, App.desktop_resolution.z);
		App.window.position.y = getInt("Screen", "window_posy", App.window.position.y, App.desktop_resolution.y, App.desktop_resolution.w);

		App.foreground_fps.active = getBool("Screen", "foreground_fps", App.foreground_fps.active);
		App.foreground_fps.range.value = getInt("Screen", "foreground_fps_value", App.foreground_fps.range.value, App.foreground_fps.range.min, App.foreground_fps.range.max);
		App.background_fps.active = getBool("Screen", "background_fps", App.background_fps.active);
		App.background_fps.range.value = getInt("Screen", "background_fps_value", App.background_fps.range.value, App.background_fps.range.min, App.background_fps.range.max);

		App.shader.preset = getString("Graphic", "shader_preset", App.shader.preset);
		App.lut.selected = getInt("Graphic", "lut", App.lut.selected, 0, App.lut.items.size() - 1);
		App.fxaa.active = getBool("Graphic", "fxaa", App.fxaa.active);
		App.fxaa.presets.selected = getInt("Graphic", "fxaa_preset", App.fxaa.presets.selected, 0, 2);

		App.sharpen.active = getBool("Graphic", "sharpen", App.sharpen.active);
		App.sharpen.strength.value = getFloat("Graphic", "sharpen_strength", App.sharpen.strength);
		App.sharpen.clamp.value = getFloat("Graphic", "sharpen_clamp", App.sharpen.clamp);
		App.sharpen.radius.value = getFloat("Graphic", "sharpen_radius", App.sharpen.radius);

		App.game.internal_scale = getInt("Graphic", "internal_scale", App.game.internal_scale, 1, 4);

		App.sprite_filter.active = getBool("Graphic", "sprite_filter", App.sprite_filter.active);
		App.sprite_filter.strength.value = getFloat("Graphic", "sprite_filter_strength", App.sprite_filter.strength);
		App.sprite_filter.sigma.value = getFloat("Graphic", "sprite_filter_sigma", App.sprite_filter.sigma);
		App.sprite_filter.steer = getBool("Graphic", "sprite_filter_steer", App.sprite_filter.steer);
		App.taa.active = getBool("Graphic", "taa", App.taa.active);
		App.hd2d = getBool("Graphic", "hd2d", App.hd2d);
		App.fx_scale.value = getInt("Graphic", "fx_scale", App.fx_scale.value, App.fx_scale.min, App.fx_scale.max);
		App.persp.active = getBool("Graphic", "persp", App.persp.active);
		App.persp.strength.value = getFloat("Graphic", "persp_strength", App.persp.strength);
		App.persp.tilt.value = getFloat("Graphic", "persp_tilt", App.persp.tilt);
		App.persp.zoom.value = getFloat("Graphic", "persp_zoom", App.persp.zoom);
		App.persp.fill = getBool("Graphic", "persp_fill", App.persp.fill);
		App.pom.active = getBool("Graphic", "pom", App.pom.active);
		App.pom.depth.value = getFloat("Graphic", "pom_depth", App.pom.depth);
		App.dof.active = getBool("Graphic", "dof", App.dof.active);
		App.dof.blur.value = getFloat("Graphic", "dof_blur", App.dof.blur);
		App.dof.focus.value = getFloat("Graphic", "dof_focus", App.dof.focus);
		App.taa.blend.value = getFloat("Graphic", "taa_blend", App.taa.blend);
		App.dlss.mode.selected = getInt("Graphic", "dlss", App.dlss.mode.selected, 0, 1);
		App.dlss.nr = getBool("Graphic", "dlss5", App.dlss.nr);
		App.dlss.nr_strength.value = getFloat("Graphic", "dlss5_strength", App.dlss.nr_strength);
		App.dlss.nr_colour.value = getFloat("Graphic", "dlss5_colour", App.dlss.nr_colour);
		App.dlss.nr_guard.value = getFloat("Graphic", "dlss5_guard", App.dlss.nr_guard);
		App.dlss.nr_style.selected = getInt("Graphic", "dlss5_style", App.dlss.nr_style.selected, 0, 2);
		App.dlss.nr_preset.selected = getInt("Graphic", "dlss5_preset", App.dlss.nr_preset.selected, 0, 3);
		App.dlss.nr_intensity.value = getFloat("Graphic", "dlss5_intensity", App.dlss.nr_intensity);
		App.dlss.nr_structure.value = getFloat("Graphic", "dlss5_structure", App.dlss.nr_structure);
		App.dlss.nr_tone.value = getFloat("Graphic", "dlss5_tone", App.dlss.nr_tone);
		App.dlss.nr_scale.value = getInt("Graphic", "dlss5_scale", App.dlss.nr_scale.value, App.dlss.nr_scale.min, App.dlss.nr_scale.max);
		App.rt.active = getBool("Graphic", "rt", App.rt.active);
		const int rt_detail = getInt("Graphic", "rt_detail", App.rt.detail.items[App.rt.detail.selected].value, 1, 4);
		App.rt.detail.selected = rt_detail >= 4 ? 2 : rt_detail >= 2 ? 1 : 0;
		App.rt.shadows = getBool("Graphic", "rt_shadows", App.rt.shadows);
		App.rt.shadow_rays.value = getInt("Graphic", "rt_shadow_rays", App.rt.shadow_rays.value, App.rt.shadow_rays.min, App.rt.shadow_rays.max);
		App.rt.ao = getBool("Graphic", "rt_ao", App.rt.ao);
		App.rt.ao_strength.value = getFloat("Graphic", "rt_ao_strength", App.rt.ao_strength);
		App.rt.ao_radius.value = getFloat("Graphic", "rt_ao_radius", App.rt.ao_radius);
		App.rt.ao_rays.value = getInt("Graphic", "rt_ao_rays", App.rt.ao_rays.value, App.rt.ao_rays.min, App.rt.ao_rays.max);
		App.rt.gi = getBool("Graphic", "rt_gi", App.rt.gi);
		App.rt.gi_strength.value = getFloat("Graphic", "rt_gi_strength", App.rt.gi_strength);
		App.rt.gi_reach.value = getFloat("Graphic", "rt_gi_reach", App.rt.gi_reach);
		App.rt.gi_rays.value = getInt("Graphic", "rt_gi_rays", App.rt.gi_rays.value, App.rt.gi_rays.min, App.rt.gi_rays.max);
		App.rt.refl = getBool("Graphic", "rt_reflections", App.rt.refl);
		App.rt.refl_strength.value = getFloat("Graphic", "rt_refl_strength", App.rt.refl_strength);
		App.rt.refl_length.value = getFloat("Graphic", "rt_refl_length", App.rt.refl_length);
		App.rt.refl_gloss.value = getFloat("Graphic", "rt_refl_gloss", App.rt.refl_gloss);
		App.rt.accumulation.value = getFloat("Graphic", "rt_accumulation", App.rt.accumulation);

		App.lighting.active = getBool("Graphic", "lighting", App.lighting.active);
		App.lighting.intensity.value = getFloat("Graphic", "lighting_intensity", App.lighting.intensity);
		App.lighting.radius.value = getFloat("Graphic", "lighting_radius", App.lighting.radius);
		App.lighting.darkness.value = getFloat("Graphic", "lighting_darkness", App.lighting.darkness);
		App.lighting.smoothing.value = getFloat("Graphic", "lighting_smoothing", App.lighting.smoothing);
		App.lighting.effects.value = getFloat("Graphic", "lighting_effects", App.lighting.effects);
		App.lighting.relief.value = getFloat("Graphic", "lighting_relief", App.lighting.relief);
		App.lighting.relief_objects.value = getFloat("Graphic", "lighting_relief_objects", App.lighting.relief_objects);
		App.ao.active = getBool("Graphic", "ao", App.ao.active);
		App.ao.strength.value = getFloat("Graphic", "ao_strength", App.ao.strength);
		App.ao.contact.value = getFloat("Graphic", "ao_contact", App.ao.contact);
		App.ao.contact_length.value = getFloat("Graphic", "ao_contact_length", App.ao.contact_length);
		App.ao.cavity.value = getFloat("Graphic", "ao_cavity", App.ao.cavity);
		App.ao.cavity_radius.value = getFloat("Graphic", "ao_cavity_radius", App.ao.cavity_radius);
		App.ao.blur.value = getFloat("Graphic", "ao_blur", App.ao.blur);
		App.gi.active = getBool("Graphic", "gi", App.gi.active);
		App.gi.strength.value = getFloat("Graphic", "gi_strength", App.gi.strength);
		App.gi.reach.value = getFloat("Graphic", "gi_reach", App.gi.reach);
		App.wet.active = getBool("Graphic", "wet", App.wet.active);
		App.wet.darken.value = getFloat("Graphic", "wet_darken", App.wet.darken);
		App.wet.reflections.value = getFloat("Graphic", "wet_reflections", App.wet.reflections);
		App.wet.length.value = getFloat("Graphic", "wet_length", App.wet.length);
		App.depth.active = getBool("Graphic", "depth", App.depth.active);
		App.depth.fog.value = getFloat("Graphic", "depth_fog", App.depth.fog);
		App.fog.active = getBool("Graphic", "fog", App.fog.active);
		App.fog.density.value = getFloat("Graphic", "fog_density", App.fog.density);
		App.fog.height.value = getFloat("Graphic", "fog_height", App.fog.height);
		App.fog.start.value = getFloat("Graphic", "fog_start", App.fog.start);
#define LOAD_FX(fx, ...) App.fx.active = getBool("Graphic", #fx, App.fx.active); for (auto [key, r] : { __VA_ARGS__ }) r->value = getFloat("Graphic", key, *r);
		LOAD_FX(glow, std::pair{ "glow_strength", &App.glow.strength }, std::pair{ "glow_radius", &App.glow.radius }, std::pair{ "glow_halos", &App.glow.halos })
		LOAD_FX(sun, std::pair{ "sun_strength", &App.sun.strength }, std::pair{ "sun_direction", &App.sun.direction }, std::pair{ "sun_elevation", &App.sun.elevation }, std::pair{ "sun_clouds", &App.sun.clouds })
		LOAD_FX(haze, std::pair{ "haze_strength", &App.haze.strength }, std::pair{ "haze_start", &App.haze.start })
		LOAD_FX(rim, std::pair{ "rim_strength", &App.rim.strength }, std::pair{ "rim_width", &App.rim.width })
		LOAD_FX(ssao, std::pair{ "ssao_strength", &App.ssao.strength }, std::pair{ "ssao_radius", &App.ssao.radius })
		LOAD_FX(ssr, std::pair{ "ssr_strength", &App.ssr.strength }, std::pair{ "ssr_gloss", &App.ssr.gloss })
		LOAD_FX(specular, std::pair{ "specular_strength", &App.specular.strength }, std::pair{ "specular_shininess", &App.specular.shininess })
		LOAD_FX(air, std::pair{ "air_strength", &App.air.strength }, std::pair{ "air_cave_mist", &App.air.cave_mist })
		LOAD_FX(round, std::pair{ "round_strength", &App.round.strength }, std::pair{ "round_reach", &App.round.reach })
		LOAD_FX(shafts, std::pair{ "shafts_strength", &App.shafts.strength }, std::pair{ "shafts_sun", &App.shafts.sun })
		LOAD_FX(particles, std::pair{ "particles_density", &App.particles.density }, std::pair{ "particles_brightness", &App.particles.brightness }, std::pair{ "particles_fireflies", &App.particles.fireflies })
		LOAD_FX(player_light, std::pair{ "player_light_strength", &App.player_light.strength }, std::pair{ "player_light_radius", &App.player_light.radius })
		LOAD_FX(water, std::pair{ "water_strength", &App.water.strength }, std::pair{ "water_size", &App.water.size }, std::pair{ "water_speed", &App.water.speed })
		App.cam_life.active = getBool("Graphic", "camera_life", App.cam_life.active); LOAD_FX(cam_life, std::pair{ "camera_life_lag", &App.cam_life.lag }, std::pair{ "camera_life_fight_zoom", &App.cam_life.fight_zoom })
#undef LOAD_FX
		App.depth.lights.value = getFloat("Graphic", "depth_shadow_lights", App.depth.lights);
		App.depth.thickness.value = getFloat("Graphic", "depth_thickness", App.depth.thickness);
		App.shadows.active = getBool("Graphic", "shadows", App.shadows.active);
		App.shadows.strength.value = getFloat("Graphic", "shadows_strength", App.shadows.strength);
		App.shadows.softness.value = getFloat("Graphic", "shadows_softness", App.shadows.softness);
		App.shadows.height.value = getFloat("Graphic", "shadows_height", App.shadows.height);
		App.shadows.length.value = getFloat("Graphic", "shadows_length", App.shadows.length);
		App.shadows.reach.value = getFloat("Graphic", "shadows_reach", App.shadows.reach);
		App.shadows.hide_d2 = getBool("Graphic", "shadows_hide_d2", App.shadows.hide_d2);
		App.shadows.contact.value = getFloat("Graphic", "shadows_contact", App.shadows.contact);
		App.anim_interp.active = getBool("Graphic", "anim_interp", App.anim_interp.active);

		App.bloom.active = getBool("Graphic", "bloom", App.bloom.active);
		App.bloom.exposure.value = getFloat("Graphic", "bloom_exposure", App.bloom.exposure);
		App.bloom.gamma.value = getFloat("Graphic", "bloom_gamma", App.bloom.gamma);

		App.viewport.stretched.x = getBool("Graphic", "stretched_horizontal", App.viewport.stretched.x);
		App.viewport.stretched.y = getBool("Graphic", "stretched_vertical", App.viewport.stretched.y);

		App.hd_cursor = getBool("Feature", "hd_cursor", App.hd_cursor);
		App.hd_text.active = getBool("Feature", "hd_text", App.hd_text.active);
		App.hd_text.scale.value = ISHDTEXT() ? 1.0f : getFloat("Feature", "hd_text_scale", App.hd_text.scale);
		App.hd_text.apply_filters = getBool("Feature", "hd_text_apply_filters", App.hd_text.apply_filters);

		// App.hd_orbs.active = getBool("Feature", "hd_orbs", App.hd_orbs.active);
		// App.hd_orbs.centered = getBool("Feature", "hd_orbs_centered", App.hd_orbs.centered);

		App.mini_map.active = getBool("Feature", "mini_map", App.mini_map.active) && ISGLIDE3X();
		App.mini_map.text_over = getBool("Feature", "mini_map_text_over", App.mini_map.text_over);
		App.mini_map.width.value = getInt("Feature", "mini_map_width", App.mini_map.width.value, App.mini_map.width.min, App.mini_map.width.max);
		App.mini_map.height.value = getInt("Feature", "mini_map_height", App.mini_map.height.value, App.mini_map.height.min, App.mini_map.height.max);

		App.motion_prediction = getBool("Feature", "motion_prediction", App.motion_prediction);
		App.skip_intro = getBool("Feature", "skip_intro", App.skip_intro);
		App.no_pickup = getBool("Feature", "no_pickup", App.no_pickup);
		App.show_item_quantity = getBool("Feature", "show_item_quantity", App.show_item_quantity);
		App.show_monster_res = getBool("Feature", "show_monster_res", App.show_monster_res);
		App.show_fps = getBool("Feature", "show_fps", App.show_fps);

		App.gl_ver.x = getInt("Other", "gl_ver_major", App.gl_ver.x, 3, 4);
		App.gl_ver.y = getInt("Other", "gl_ver_minor", App.gl_ver.y, 0, 6);
		App.gl_ver.y = App.gl_ver.x == 3 ? 3 : App.gl_ver.y;

		App.use_compute_shader = getBool("Other", "use_compute_shader", App.use_compute_shader);
		App.frame_latency = getInt("Other", "frame_latency", App.frame_latency, 1, 5);

		App.dlls_early = getString("Other", "load_dlls_early", App.dlls_early);
		App.dlls_late = getString("Other", "load_dlls_late", App.dlls_late);
	}

	// clang-format off
	std::vector<std::pair<uint32_t, uint32_t>> window_sizes = {
		{  800, 600 }, {  960, 720 }, { 1024, 768 }, { 1200,  900 }, { 1280,  960 }, { 1440, 1080 }, { 1600, 1200 }, { 1920, 1440 }, { 2560, 1920 }, { 2732, 2048 },
		{ 1068, 600 }, { 1280, 720 }, { 1600, 900 }, { 1920, 1080 }, { 2048, 1152 }, { 2560, 1440 }, { 3200, 1800 }, { 3840, 2160 },
	};
	// clang-format on

	int index = 1;
	App.resolutions.items.push_back({ "Custom Size", glm::uvec2(0, 0) });
	for (size_t i = 0; i < window_sizes.size(); i++) {
		const auto& p = window_sizes[i];
		if (App.desktop_resolution.z <= (int)p.first || App.desktop_resolution.w <= (int)p.second)
			continue;

		char label[50] = { 0 };
		bool is_4x3 = p.first / 4 == p.second / 3;
		sprintf_s(label, 50, "%d x %d (%s)", p.first, p.second, (is_4x3 ? "4:3" : "16:9"));
		App.resolutions.items.push_back({ label, glm::uvec2(p.first, p.second) });

		if (App.window.size.x == p.first && App.window.size.y == p.second)
			App.resolutions.selected = index;
		index++;
	}

	saveIni();
	applyHD2D(); // after saveIni: parked effects must not be written out as off
}

}