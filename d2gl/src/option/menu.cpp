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
#include "menu.h"
#include "d2/common.h"
#include "helpers.h"
#include "ini.h"
#include "modules/hd_text.h"
#include "modules/mini_map.h"
#include "modules/motion_prediction.h"
#include "win32.h"
#include "graphic/rt_bridge.h"

namespace d2gl::option {

#define drawCombo_m(a, b, c, d, e, id)  \
	static int opt_##id = b##.selected; \
	if (drawCombo(a, &b, c, d, &opt_##id, e))

#define drawCheckbox_m(a, b, c, id) \
	static bool opt_##id = b;       \
	if (drawCheckbox(a, &b, c, &opt_##id))

#define drawSlider_m(type, a, b, c, d, id) \
	static type opt_##id = b##.value;      \
	if (drawSlider(#id, a, &b, c, d, &opt_##id))

#define checkChanged(x) \
	if (!changed && x)  \
	changed = true

Menu::Menu()
{
	m_colors[Color::Default] = ImColor(199, 179, 119);
	m_colors[Color::Orange] = ImColor(255, 150, 0);
	m_colors[Color::White] = ImColor(255, 255, 255, 180);
	m_colors[Color::Gray] = ImColor(150, 150, 150);

	ImGuiStyle& style = ImGui::GetStyle();
	style.Colors[ImGuiCol_WindowBg] = ImColor(0, 0, 0);
	style.Colors[ImGuiCol_Border] = ImColor(34, 34, 34);
	style.Colors[ImGuiCol_Separator] = ImColor(34, 34, 34);
	style.Colors[ImGuiCol_Text] = m_colors[Color::Default];
	style.Colors[ImGuiCol_TitleBg] = ImColor(0, 0, 0, 240);
	style.Colors[ImGuiCol_TitleBgActive] = ImColor(0, 0, 0, 240);
	style.Colors[ImGuiCol_Header] = ImColor(25, 25, 25);
	style.Colors[ImGuiCol_HeaderActive] = ImColor(45, 45, 45);
	style.Colors[ImGuiCol_HeaderHovered] = ImColor(35, 35, 35);
	style.Colors[ImGuiCol_SliderGrab] = ImColor(60, 60, 60);
	style.Colors[ImGuiCol_SliderGrabActive] = m_colors[Color::Orange];
	style.Colors[ImGuiCol_CheckMark] = m_colors[Color::Orange];
	style.Colors[ImGuiCol_FrameBg] = ImColor(25, 25, 25);
	style.Colors[ImGuiCol_FrameBgHovered] = ImColor(35, 35, 35);
	style.Colors[ImGuiCol_FrameBgActive] = ImColor(45, 45, 45);
	style.Colors[ImGuiCol_Button] = ImColor(25, 25, 25);
	style.Colors[ImGuiCol_ButtonHovered] = ImColor(35, 35, 35);
	style.Colors[ImGuiCol_ButtonActive] = ImColor(45, 45, 45);
	style.Colors[ImGuiCol_ScrollbarBg] = ImColor(10, 10, 10);
	style.Colors[ImGuiCol_ScrollbarGrab] = ImColor(25, 25, 25);
	style.Colors[ImGuiCol_ScrollbarGrabHovered] = ImColor(35, 35, 35);
	style.Colors[ImGuiCol_ScrollbarGrabActive] = ImColor(45, 45, 45);
	style.Colors[ImGuiCol_Tab] = ImColor(30, 30, 30, 150);
	style.Colors[ImGuiCol_TabActive] = ImColor(40, 40, 40);
	style.Colors[ImGuiCol_TabHovered] = ImColor(40, 40, 40, 200);
	style.Colors[ImGuiCol_TabUnfocused] = ImColor(30, 30, 30, 150);
	style.Colors[ImGuiCol_TabUnfocusedActive] = ImColor(40, 40, 40);

	style.ScrollbarSize = 10.0f;
	style.ScrollbarRounding = 0.0f;
	style.WindowTitleAlign.x = 0.5f;
	style.WindowPadding = { 16.0f, 16.0f };
	style.WindowBorderSize = 1.0f;
	style.WindowRounding = 0.0f;
	style.ItemInnerSpacing = { 10.0f, 0.0f };
	style.FrameRounding = 2.0f;
	style.FramePadding = { 4.0f, 4.0f };
	style.FrameBorderSize = 1.0f;
	style.ChildRounding = 0.0f;
	style.TabRounding = 2.0f;
	style.PopupRounding = 2.0f;
	style.GrabRounding = 1.0f;
	style.GrabMinSize = 30.0f;
	style.DisabledAlpha = 0.4f;

	ImGuiIO& io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
	io.IniFilename = NULL;

	BufferData font1 = helpers::loadFile("assets\\fonts\\ExocetBlizzardMedium.otf");
	BufferData font2 = helpers::loadFile("assets\\fonts\\Formal436BT.ttf");

	io.Fonts->AddFontDefault();
	m_fonts[20] = font1.size ? io.Fonts->AddFontFromMemoryTTF((void*)font1.data, font1.size, 20.0f) : io.Fonts->Fonts[0];
	m_fonts[17] = font1.size ? io.Fonts->AddFontFromMemoryTTF((void*)font1.data, font1.size, 17.0f) : io.Fonts->Fonts[0];
	m_fonts[15] = font1.size ? io.Fonts->AddFontFromMemoryTTF((void*)font1.data, font1.size, 15.0f) : io.Fonts->Fonts[0];
	m_fonts[14] = font2.size ? io.Fonts->AddFontFromMemoryTTF((void*)font2.data, font2.size, 14.0f) : io.Fonts->Fonts[0];
	m_fonts[12] = font2.size ? io.Fonts->AddFontFromMemoryTTF((void*)font2.data, font2.size, 12.0f) : io.Fonts->Fonts[0];

	App.menu_title += (ISGLIDE3X() ? " (Glide / " : " (DDraw / ");
	App.menu_title += "OpenGL: " + App.gl_ver_str + " / D2LoD: " + helpers::getVersionString() + " / " + helpers::getLangString() + ")";
}

void Menu::toggle(bool force)
{
	m_visible = force ? true : !m_visible;

	if (m_visible) {
		m_options.vsync = App.vsync;
		m_options.window = App.window;
		m_options.foreground_fps = App.foreground_fps;
		m_options.background_fps = App.background_fps;
		m_options.unlock_cursor = App.cursor.unlock;

		m_closing = false;
	}
}

void Menu::check()
{
	if (m_closing) {
		win32::setCursorLock();
		SendMessage(App.hwnd, WM_SYSKEYUP, VK_CONTROL, 0);
		m_closing = false;
	}

	if (m_changed) {
		App.context->setFpsLimit(!App.vsync && App.foreground_fps.active, App.foreground_fps.range.value);

		win32::setWindowRect();
		win32::windowResize();
		m_changed = false;
	}
}

void Menu::draw()
{
	if (!m_visible)
		return;

	App.context->imguiStartFrame();

	ImVec2 window_pos = { (float)App.window.size.x * 0.5f, (float)App.window.size.y * 0.5f };
	ImVec2 max_size = { (float)App.window.size.x - 20.0f, (float)App.window.size.y - 20.0f };
	static ImGuiWindowFlags window_flags =
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize |
		ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;
	static ImGuiCond window_pos_cond = ImGuiCond_Appearing;

	ImGui::SetNextWindowSize({ 680.0f, 540.0f }, ImGuiCond_Always);
	ImGui::SetNextWindowSizeConstraints({ 10.0f, 10.0f }, max_size);
	ImGui::SetNextWindowPos(window_pos, window_pos_cond, ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowBgAlpha(0.90f);
	ImGui::PushFont(m_fonts[20]);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 10.0f, 10.0f });
	ImGui::Begin(App.menu_title.c_str(), &m_visible, window_flags);
	ImGui::PopStyleVar();
	window_pos_cond = ImGuiCond_Appearing;

	// clang-format off
	const ImVec4 col = ImColor(50, 50, 50);
	static int active_tab = 0;

	ImGui::PushStyleColor(ImGuiCol_Border, col);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 16.0f, 10.0f });
	if (ImGui::BeginTabBar("tabs", ImGuiTabBarFlags_None)) {
		ImGui::PopStyleVar();
		ImGui::PopStyleColor();
		ImGui::SetCursorPos({ 450.0f, 74.0f });
		ImGui::PushFont(m_fonts[14]);
		ImGui::PushStyleColor(ImGuiCol_Text, m_colors[Color::Gray]);
		ImGui::Text("D2GL v%s by Bayaraa. MXL v%s", App.version_str.c_str(), App.mxl_ver.c_str());
		ImGui::PopStyleColor();
		ImGui::PopFont();	
		// ImGui::SetTabItemClosed("Screen");
		if (tabBegin("Screen", 0, &active_tab)) {
			bool changed = m_options.pos_changed;
			childBegin("##w1", true, true);
			drawCheckbox_m("Fullscreen", m_options.window.fullscreen, "Game will run in windowed mode if unchecked.", fullscreen);
			checkChanged(m_options.window.fullscreen != App.window.fullscreen);
			drawSeparator();
			ImGui::BeginDisabled(m_options.window.fullscreen);
				drawCombo_m("Window Size", App.resolutions, "", false, 17, resolutions);
				checkChanged(App.resolutions.items[App.resolutions.selected].value != m_options.window.size_save);
				ImGui::Dummy({ 0.0f, 1.0f });
				ImGui::BeginDisabled(App.resolutions.selected);
					drawInput2("##ws", "Input custom width & height. (min: 800 x 600)", (glm::ivec2*)(&m_options.window.size_save), { 800, 600 }, { App.desktop_resolution.z, App.desktop_resolution.w });
					checkChanged(!App.resolutions.selected && App.window.size != m_options.window.size_save);
				ImGui::EndDisabled();
				drawSeparator();
				drawCheckbox_m("Centered Window", m_options.window.centered, "Make window centered to desktop screen.", centered_window);
				checkChanged(m_options.window.centered != App.window.centered);
				ImGui::Dummy({ 0.0f, 2.0f });
				ImGui::BeginDisabled(m_options.window.centered);
					drawInput2("##wp", "Window position from top left corner.", &m_options.window.position, { App.desktop_resolution.x, App.desktop_resolution.y }, { App.desktop_resolution.z, App.desktop_resolution.w });
					checkChanged(!m_options.window.centered && App.window.position != m_options.window.position);
				ImGui::EndDisabled();
			ImGui::EndDisabled();
			drawSeparator();
			drawCheckbox_m("Unlock Cursor", m_options.unlock_cursor, "Cursor will not locked within window.", unlock_cursor);
			checkChanged(m_options.unlock_cursor != App.cursor.unlock);
			childSeparator("##w2", true);
			drawCheckbox_m("V-Sync", m_options.vsync, "Vertical Synchronization.", vsync);
			checkChanged(m_options.vsync != App.vsync);
			drawSeparator();
			ImGui::BeginDisabled(App.d2fps_mod);
				ImGui::BeginDisabled(m_options.vsync);
					drawCheckbox_m("Max Foreground FPS", m_options.foreground_fps.active, "", foreground_fps);
					checkChanged(!m_options.vsync && m_options.foreground_fps.active != App.foreground_fps.active);
					ImGui::BeginDisabled(!m_options.foreground_fps.active);
						drawSlider_m(int, "", m_options.foreground_fps.range, "%d", "Max fps when game window is active.", foreground_fps_val);
						checkChanged(!m_options.vsync && m_options.foreground_fps.active && m_options.foreground_fps.range.value != App.foreground_fps.range.value);
					ImGui::EndDisabled();
				ImGui::EndDisabled();
				drawSeparator();
				drawCheckbox_m("Max Background FPS", m_options.background_fps.active, "", background_fps);
				checkChanged(m_options.background_fps.active != App.background_fps.active);
				ImGui::BeginDisabled(!m_options.background_fps.active);
					drawSlider_m(int, "", m_options.background_fps.range, "%d", "Max fps when game window is in inactive.", background_fps_val);
					checkChanged(m_options.background_fps.active && m_options.background_fps.range.value != App.background_fps.range.value);
				ImGui::EndDisabled();
			ImGui::EndDisabled();
			drawSeparator();
			drawCheckbox_m("Auto Minimize", m_options.window.auto_minimize, "Auto minimize when lose focus while in fullscreen.", auto_minimize);
			checkChanged(m_options.window.auto_minimize != App.window.auto_minimize);
			drawSeparator();
			drawCheckbox_m("Dark Mode", m_options.window.dark_mode, "Dark window title bar. Affect on next launch.", dark_mode);
			checkChanged(m_options.window.dark_mode != App.window.dark_mode);
			childEnd();
			ImGui::BeginDisabled(!changed);
				if (drawNav("Apply Changes")) {
					if (App.resolutions.selected) {
						const auto val = App.resolutions.items[App.resolutions.selected].value;
						m_options.window.size_save = val;
					}

					if (App.window.size != m_options.window.size_save || App.window.fullscreen != m_options.window.fullscreen)
						window_pos_cond = ImGuiCond_Always;

					App.window.fullscreen = m_options.window.fullscreen;
					App.window.size = m_options.window.size_save;
					App.window.size_save = m_options.window.size_save;
					App.window.centered = m_options.window.centered;
					App.window.position = m_options.window.position;
					App.cursor.unlock = m_options.unlock_cursor;
					App.window.auto_minimize = m_options.window.auto_minimize;
					App.window.dark_mode = m_options.window.dark_mode;
					App.vsync = m_options.vsync;
					App.foreground_fps = m_options.foreground_fps;
					App.background_fps = m_options.background_fps;

					saveBool("Screen", "fullscreen", App.window.fullscreen);
					saveInt("Screen", "window_width", App.window.size.x);
					saveInt("Screen", "window_height", App.window.size.y);
					saveBool("Screen", "centered_window", App.window.centered);
					saveInt("Screen", "window_posx", App.window.position.x);
					saveInt("Screen", "window_posy", App.window.position.y);

					saveBool("Screen", "unlock_cursor", App.cursor.unlock);
					saveBool("Screen", "auto_minimize", App.window.auto_minimize);
					saveBool("Screen", "dark_mode", App.window.dark_mode);
					saveBool("Screen", "vsync", App.vsync);

					saveBool("Screen", "foreground_fps", App.foreground_fps.active);
					saveInt("Screen", "foreground_fps_value", App.foreground_fps.range.value);
					saveBool("Screen", "background_fps", App.background_fps.active);
					saveInt("Screen", "background_fps_value", App.background_fps.range.value);

					m_options.pos_changed = false;
					m_changed = true;
				}
			ImGui::EndDisabled();
			tabEnd();
		}
		if (tabBegin("Graphics", 1, &active_tab)) {
			drawCombo_m("Upscale Shader Preset", App.shader.presets, "", true, 17, shader_preset);
			ImGui::SameLine(0.0f, 4.0f);
			ImGui::BeginDisabled(App.shader.selected == App.shader.presets.selected);
				if (drawButton("Apply", { 100.0f, 0.0f }))
					App.shader.selected = App.shader.presets.selected;
			ImGui::EndDisabled();
			drawDescription("RetroArch's slang shader preset files (.slangp).", m_colors[Color::Gray]);
			childBegin("##w3", true);
			drawSeparator();
			drawCheckbox_m("Luma Sharpen", App.sharpen.active, "", sharpen)
				saveBool("Graphic", "sharpen", App.sharpen.active);
			ImGui::BeginDisabled(!App.sharpen.active);
				drawSlider_m(float, "", App.sharpen.strength, "%.3f", "", sharpen_strength)
					saveFloat("Graphic", "sharpen_strength", App.sharpen.strength.value);
				drawDescription("Strength of the sharpening.", m_colors[Color::Gray], 12);
				drawSlider_m(float, "", App.sharpen.clamp, "%.3f", "", sharpen_clamp)
					saveFloat("Graphic", "sharpen_clamp", App.sharpen.clamp.value);
				drawDescription("Limit maximum amount of sharpening pixel.", m_colors[Color::Gray], 12);
				drawSlider_m(float, "", App.sharpen.radius, "%.3f", "", sharpen_radius)
					saveFloat("Graphic", "sharpen_radius", App.sharpen.radius.value);
				drawDescription("Radius of the sampling pattern.", m_colors[Color::Gray], 12);
			ImGui::EndDisabled();
			drawSeparator();
			drawCheckbox_m("FXAA", App.fxaa.active, "Fast approximate anti-aliasing.", fxaa)
				saveBool("Graphic", "fxaa", App.fxaa.active);
			ImGui::BeginDisabled(!App.fxaa.active);
				drawCombo_m("", App.fxaa.presets, "FXAA quality presets.", false, 17, fxaa_preset)
					saveInt("Graphic", "fxaa_preset", App.fxaa.presets.selected);
			ImGui::EndDisabled();
			childSeparator("##w4");
			drawSeparator();
			ImGui::BeginDisabled(!ISGLIDE3X());
				drawCombo_m("Color Grading", App.lut, "Lookup table (LUT).", false, 17, lut)
					saveInt("Graphic", "lut", App.lut.selected);
				drawSeparator();
				drawCheckbox_m("Bloom Effect", App.bloom.active, "", bloom)
					saveBool("Graphic", "bloom", App.bloom.active);
				ImGui::BeginDisabled(!App.bloom.active);
					drawSlider_m(float, "", App.bloom.exposure, "%.3f", "", bloom_exposure)
						saveFloat("Graphic", "bloom_exposure", App.bloom.exposure.value);
					drawDescription("Bloom exposure setting.", m_colors[Color::Gray], 12);
					drawSlider_m(float, "", App.bloom.gamma, "%.3f", "", bloom_gamma)
						saveFloat("Graphic", "bloom_gamma", App.bloom.gamma.value);
					drawDescription("Bloom Gamma setting.", m_colors[Color::Gray], 12);
				ImGui::EndDisabled();
			ImGui::EndDisabled();
			drawSeparator();
			drawLabel("Stretched Viewport", m_colors[Color::Orange]);
			drawCheckbox_m("Horizontal", App.viewport.stretched.x, "", stretched_horizontal)
			{
				App.context->getCommandBuffer()->resize();
				saveBool("Graphic", "stretched_horizontal", App.viewport.stretched.x);
			}
			ImGui::SameLine(150.0f);
			drawCheckbox_m("Vertical", App.viewport.stretched.y, "", stretched_vertical)
			{
				App.context->getCommandBuffer()->resize();
				saveBool("Graphic", "stretched_vertical", App.viewport.stretched.y);
			}
			drawDescription("Stretch viewport to window size.", m_colors[Color::Gray], 14);
			childEnd();
			tabEnd();
		}
		if (tabBegin("HD-2D", 5, &active_tab)) {
			ImGui::BeginDisabled(!ISGLIDE3X());
			drawCheckbox_m("HD-2D Effects", App.hd2d, "Master switch: everything on this tab off or back on at once, for a quick before/after. Shortcut: Ctrl+Shift+O.", hd2d)
			{
				applyHD2D();
				saveBool("Graphic", "hd2d", App.hd2d);
			}
			ImGui::BeginDisabled(!App.hd2d);
			drawSlider_m(int, "Effects Resolution (%)", App.fx_scale, "%d", "Resolution the costly effects (3D light shadows, ray tracing) are worked out at, in % of the render size. Lower is faster and softer.", fx_scale)
				saveInt("Graphic", "fx_scale", App.fx_scale.value);
			childBegin("##hd1", true);
				drawLabel("Image", m_colors[Color::Orange]);
				if (ImGui::CollapsingHeader("Perspective Camera##hdr")) {
					drawCheckbox_m("Perspective Camera", App.persp.active, "Views the world through a perspective camera: near things larger, far things smaller, parallax while scrolling.", persp)
						saveBool("Graphic", "persp", App.persp.active);
					ImGui::BeginDisabled(!App.persp.active);
						drawSlider_m(float, "", App.persp.strength, "%.3f", "", persp_strength)
							saveFloat("Graphic", "persp_strength", App.persp.strength.value);
						drawDescription("Strength: higher = closer camera, stronger perspective.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.persp.tilt, "%.2f", "", persp_tilt)
							saveFloat("Graphic", "persp_tilt", App.persp.tilt.value);
						drawDescription("Tilt: + looks more top-down (tall things lean more), - flatter (depth converges more).", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.persp.zoom, "%.2f", "", persp_zoom)
							saveFloat("Graphic", "persp_zoom", App.persp.zoom.value);
						drawDescription("Zoom: 1 = the original game's scale at your character.", m_colors[Color::Gray], 12);
						drawCheckbox_m("Fill Corners", App.persp.fill, "Zooms in until the corners always hold ground. Rarely needed: the game now draws past its own view for the camera.", persp_fill)
							saveBool("Graphic", "persp_fill", App.persp.fill);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Camera Life##hdr")) {
					drawCheckbox_m("Enable Camera Life", App.cam_life.active, "The camera trails you a little when you start moving and leans in during fights (needs Perspective Camera).", camera_life)
						saveBool("Graphic", "camera_life", App.cam_life.active);
					ImGui::BeginDisabled(!App.cam_life.active);
						drawSlider_m(float, "", App.cam_life.lag, "%.0f", "", camera_life_lag)
							saveFloat("Graphic", "camera_life_lag", App.cam_life.lag.value);
						drawDescription("How far it trails (game px).", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.cam_life.fight_zoom, "%.3f", "", camera_life_fight_zoom)
							saveFloat("Graphic", "camera_life_fight_zoom", App.cam_life.fight_zoom.value);
						drawDescription("Extra zoom in fights.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Parallax Depth##hdr")) {
					drawCheckbox_m("Parallax Depth", App.pom.active, "Parallax occlusion: floor stones and wall relief get real depth that shifts as the camera moves. Needs the perspective camera and dynamic lighting.", pom)
						saveBool("Graphic", "pom", App.pom.active);
					ImGui::BeginDisabled(!App.pom.active);
						drawSlider_m(float, "", App.pom.depth, "%.0f", "", pom_depth)
							saveFloat("Graphic", "pom_depth", App.pom.depth.value);
						drawDescription("Depth: how deep the bumps go (game px).", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Depth of Field##hdr")) {
					drawCheckbox_m("Depth of Field", App.dof.active, "Tilt-shift blur of things far behind or in front of your character. Needs TAA.", dof)
						saveBool("Graphic", "dof", App.dof.active);
					ImGui::BeginDisabled(!App.dof.active);
						drawSlider_m(float, "", App.dof.blur, "%.1f", "", dof_blur)
							saveFloat("Graphic", "dof_blur", App.dof.blur.value);
						drawDescription("Blur: strongest blur radius (game px).", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.dof.focus, "%.0f", "", dof_focus)
							saveFloat("Graphic", "dof_focus", App.dof.focus.value);
						drawDescription("Focus: depth around your character kept sharp (game px).", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Sprite Filter##hdr")) {
					drawCheckbox_m("Sprite Filter", App.sprite_filter.active, "Edge-preserving denoise per sprite (floors strongest, UI untouched).", sprite_filter)
						saveBool("Graphic", "sprite_filter", App.sprite_filter.active);
					ImGui::BeginDisabled(!App.sprite_filter.active);
						drawSlider_m(float, "", App.sprite_filter.strength, "%.3f", "", sprite_filter_strength)
							saveFloat("Graphic", "sprite_filter_strength", App.sprite_filter.strength.value);
						drawDescription("How much grit is smoothed away.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.sprite_filter.sigma, "%.3f", "", sprite_filter_sigma)
							saveFloat("Graphic", "sprite_filter_sigma", App.sprite_filter.sigma.value);
						drawDescription("Color difference treated as grit (higher = softer edges).", m_colors[Color::Gray], 12);
						drawCheckbox_m("Steering Kernel", App.sprite_filter.steer, "Edge-direction aware smoothing: straight edges stay straight, grit between them is averaged (off: xBR).", sprite_filter_steer)
							saveBool("Graphic", "sprite_filter_steer", App.sprite_filter.steer);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Temporal Anti-Aliasing##hdr")) {
					drawCheckbox_m("Temporal Anti-Aliasing", App.taa.active, "Blends sub-pixel shifted frames over time: finer edges, no shimmer while scrolling.", taa)
						saveBool("Graphic", "taa", App.taa.active);
					ImGui::BeginDisabled(!App.taa.active);
						drawSlider_m(float, "", App.taa.blend, "%.3f", "", taa_blend)
							saveFloat("Graphic", "taa_blend", App.taa.blend.value);
						drawDescription("Weight of each new frame (lower = smoother, more trailing).", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("NVIDIA DLSS##hdr")) {
					drawCombo_m("DLSS", App.dlss.mode, "Anti-aliasing by NVIDIA DLSS in TAA's place (DLAA: at the render size). Needs an RTX GPU, d2rt.exe and NVIDIA's nvngx_dlss.dll in the game folder.", false, 17, dlss_mode)
						saveInt("Graphic", "dlss", App.dlss.mode.selected);
					drawCheckbox_m("DLSS 5 (unofficial)", App.dlss.nr, "NVIDIA's neural rendering model over the finished world. Not supported by NVIDIA; RTX 50 officially. Needs nvngx_dlssnr.dll in the game folder.", dlss5)
						saveBool("Graphic", "dlss5", App.dlss.nr);
					if (DLSSON())
						drawDescription(rtbridge::status(), m_colors[Color::Gray], 12);
					ImGui::BeginDisabled(!App.dlss.nr);
						drawSlider_m(float, "Detail strength", App.dlss.nr_strength, "%.2f", "", dlss5_strength)
							saveFloat("Graphic", "dlss5_strength", App.dlss.nr_strength.value);
						drawSlider_m(float, "Colour strength", App.dlss.nr_colour, "%.2f", "", dlss5_colour)
							saveFloat("Graphic", "dlss5_colour", App.dlss.nr_colour.value);
						drawSlider_m(float, "Highlight guard", App.dlss.nr_guard, "%.2f", "", dlss5_guard)
							saveFloat("Graphic", "dlss5_guard", App.dlss.nr_guard.value);
						drawCombo_m("Style", App.dlss.nr_style, "", false, 17, dlss5_style)
							saveInt("Graphic", "dlss5_style", App.dlss.nr_style.selected);
						drawCombo_m("Model preset", App.dlss.nr_preset, "", false, 17, dlss5_preset)
							saveInt("Graphic", "dlss5_preset", App.dlss.nr_preset.selected);
						drawSlider_m(float, "Intensity", App.dlss.nr_intensity, "%.2f", "", dlss5_intensity)
							saveFloat("Graphic", "dlss5_intensity", App.dlss.nr_intensity.value);
						drawSlider_m(float, "Local structure", App.dlss.nr_structure, "%.2f", "", dlss5_structure)
							saveFloat("Graphic", "dlss5_structure", App.dlss.nr_structure.value);
						drawSlider_m(float, "Local tone", App.dlss.nr_tone, "%.2f", "", dlss5_tone)
							saveFloat("Graphic", "dlss5_tone", App.dlss.nr_tone.value);
						drawSlider_m(int, "Model resolution (%)", App.dlss.nr_scale, "%d", "", dlss5_scale)
							saveInt("Graphic", "dlss5_scale", App.dlss.nr_scale.value);
						drawDescription("Style, preset, intensity, structure, tone and resolution rebuild the model (a short hitch).", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Ray Tracing##hdr")) {
					drawCheckbox_m("Ray Tracing", App.rt.active, "Shadows, ambient occlusion, bounced light and floor reflections traced (DXR) through the 3D depth's scene, at the effects resolution. Needs 3D Depth, a ray tracing GPU and d2rt.exe in the game folder. Heavy.", rt)
						saveBool("Graphic", "rt", App.rt.active);
					if (App.rt.active && !App.depth.active)
						drawDescription("Turn on 3D Depth: the rays need its scene.", m_colors[Color::Orange], 12);
					else if (RTON())
						drawDescription(rtbridge::rtStatus(), m_colors[Color::Gray], 12);
					ImGui::BeginDisabled(!App.rt.active);
						drawCombo_m("Scene detail", App.rt.detail, "Size of the traced scene's cells: finer catches thin things, coarser is faster.", false, 17, rt_detail)
							saveInt("Graphic", "rt_detail", App.rt.detail.items[App.rt.detail.selected].value);
						drawSlider_m(float, "Accumulation", App.rt.accumulation, "%.2f", "Weight of each new frame (lower = smoother, more trailing).", rt_accumulation)
							saveFloat("Graphic", "rt_accumulation", App.rt.accumulation.value);
						drawCheckbox_m("Shadows", App.rt.shadows, "Light shadows from rays, in place of Light Shadows' height-buffer tracing (its strength and softness still apply).", rt_shadows)
							saveBool("Graphic", "rt_shadows", App.rt.shadows);
						ImGui::BeginDisabled(!App.rt.shadows);
							drawSlider_m(int, "Shadow rays", App.rt.shadow_rays, "%d", "Per light and pixel.", rt_shadow_rays)
								saveInt("Graphic", "rt_shadow_rays", App.rt.shadow_rays.value);
						ImGui::EndDisabled();
						drawCheckbox_m("Ambient occlusion", App.rt.ao, "Rays over each surface's hemisphere; in Depth AO's place.", rt_ao)
							saveBool("Graphic", "rt_ao", App.rt.ao);
						ImGui::BeginDisabled(!App.rt.ao);
							drawSlider_m(float, "AO strength", App.rt.ao_strength, "%.2f", "", rt_ao_strength)
								saveFloat("Graphic", "rt_ao_strength", App.rt.ao_strength.value);
							drawSlider_m(float, "AO radius", App.rt.ao_radius, "%.0f", "Game px.", rt_ao_radius)
								saveFloat("Graphic", "rt_ao_radius", App.rt.ao_radius.value);
							drawSlider_m(int, "AO rays", App.rt.ao_rays, "%d", "", rt_ao_rays)
								saveInt("Graphic", "rt_ao_rays", App.rt.ao_rays.value);
						ImGui::EndDisabled();
						drawCheckbox_m("Global illumination", App.rt.gi, "One bounce: what each ray hits (the game's image, the dynamic lights, glow) lights the surface. In Bounced Light's place.", rt_gi)
							saveBool("Graphic", "rt_gi", App.rt.gi);
						ImGui::BeginDisabled(!App.rt.gi);
							drawSlider_m(float, "GI strength", App.rt.gi_strength, "%.2f", "", rt_gi_strength)
								saveFloat("Graphic", "rt_gi_strength", App.rt.gi_strength.value);
							drawSlider_m(float, "GI reach", App.rt.gi_reach, "%.0f", "Game px.", rt_gi_reach)
								saveFloat("Graphic", "rt_gi_reach", App.rt.gi_reach.value);
							drawSlider_m(int, "GI rays", App.rt.gi_rays, "%d", "", rt_gi_rays)
								saveInt("Graphic", "rt_gi_rays", App.rt.gi_rays.value);
						ImGui::EndDisabled();
						drawCheckbox_m("Reflections", App.rt.refl, "Floors reflect what stands on them, off screen edges included; in Screen-Space Reflections' place.", rt_refl)
							saveBool("Graphic", "rt_reflections", App.rt.refl);
						ImGui::BeginDisabled(!App.rt.refl);
							drawSlider_m(float, "Reflection strength", App.rt.refl_strength, "%.2f", "", rt_refl_strength)
								saveFloat("Graphic", "rt_refl_strength", App.rt.refl_strength.value);
							drawSlider_m(float, "Reflection length", App.rt.refl_length, "%.0f", "Game px.", rt_refl_length)
								saveFloat("Graphic", "rt_refl_length", App.rt.refl_length.value);
							drawSlider_m(float, "Roughness", App.rt.refl_gloss, "%.2f", "0: mirror.", rt_refl_gloss)
								saveFloat("Graphic", "rt_refl_gloss", App.rt.refl_gloss.value);
						ImGui::EndDisabled();
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Animation Smoothing##hdr")) {
					drawCheckbox_m("Animation Smoothing", App.anim_interp.active, "Blend unit animation frames into each other between game ticks.", anim_interp)
						saveBool("Graphic", "anim_interp", App.anim_interp.active);
				}
			childSeparator("##hd2");
				drawLabel("Lighting", m_colors[Color::Orange]);
				if (ImGui::CollapsingHeader("Dynamic Lighting##hdr")) {
					drawCheckbox_m("Dynamic Lighting", App.lighting.active, "Glowing effects (spells, fire, auras) light the scene.", lighting)
						saveBool("Graphic", "lighting", App.lighting.active);
					ImGui::BeginDisabled(!App.lighting.active);
					drawSlider_m(float, "", App.lighting.intensity, "%.3f", "", lighting_intensity)
						saveFloat("Graphic", "lighting_intensity", App.lighting.intensity.value);
					drawDescription("Light strength.", m_colors[Color::Gray], 12);
					drawSlider_m(float, "", App.lighting.radius, "%.3f", "", lighting_radius)
						saveFloat("Graphic", "lighting_radius", App.lighting.radius.value);
					drawDescription("How far light reaches.", m_colors[Color::Gray], 12);
					drawSlider_m(float, "", App.lighting.darkness, "%.3f", "", lighting_darkness)
						saveFloat("Graphic", "lighting_darkness", App.lighting.darkness.value);
					drawDescription("Darkens the scene so lights stand out.", m_colors[Color::Gray], 12);
					drawSlider_m(float, "", App.lighting.smoothing, "%.3f", "", lighting_smoothing)
						saveFloat("Graphic", "lighting_smoothing", App.lighting.smoothing.value);
					drawDescription("Calms light flicker (higher = slower to react).", m_colors[Color::Gray], 12);
					drawSlider_m(float, "", App.lighting.effects, "%.2f", "", lighting_effects)
						saveFloat("Graphic", "lighting_effects", App.lighting.effects.value);
					drawDescription("Brightness of spells and glowing effects.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				ImGui::BeginDisabled(!App.lighting.active);
				if (ImGui::CollapsingHeader("Surface Relief##hdr")) {
					drawSlider_m(float, "", App.lighting.relief, "%.2f", "", lighting_relief)
						saveFloat("Graphic", "lighting_relief", App.lighting.relief.value);
					drawDescription("Floors: bumps catch the light.", m_colors[Color::Gray], 12);
					drawSlider_m(float, "", App.lighting.relief_objects, "%.2f", "", lighting_relief_objects)
						saveFloat("Graphic", "lighting_relief_objects", App.lighting.relief_objects.value);
					drawDescription("Walls and characters: bumps catch the light.", m_colors[Color::Gray], 12);
				}
				if (ImGui::CollapsingHeader("Light Shadows##hdr")) {
					drawCheckbox_m("Light Shadows", App.shadows.active, "Characters and objects cast soft shadows from nearby lights.", shadows)
						saveBool("Graphic", "shadows", App.shadows.active);
					ImGui::BeginDisabled(!App.shadows.active);
						drawSlider_m(float, "", App.shadows.strength, "%.3f", "", shadows_strength)
							saveFloat("Graphic", "shadows_strength", App.shadows.strength.value);
						drawDescription("How dark shadows are.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.shadows.softness, "%.1f", "", shadows_softness)
							saveFloat("Graphic", "shadows_softness", App.shadows.softness.value);
						drawDescription("Light size: softer shadow edges.", m_colors[Color::Gray], 12);
						ImGui::BeginDisabled(App.depth.active); // 3D: lights know their height, rays their length
							drawSlider_m(float, "", App.shadows.height, "%.0f", "", shadows_height)
								saveFloat("Graphic", "shadows_height", App.shadows.height.value);
							drawDescription("Light height: lower = longer shadows (not with 3D).", m_colors[Color::Gray], 12);
							drawSlider_m(float, "", App.shadows.length, "%.2f", "", shadows_length)
								saveFloat("Graphic", "shadows_length", App.shadows.length.value);
							drawDescription("Longest shadow, in body heights (not with 3D).", m_colors[Color::Gray], 12);
						ImGui::EndDisabled();
						ImGui::BeginDisabled(!App.depth.active);
							drawSlider_m(float, "", App.depth.lights, "%.0f", "", depth_shadow_lights)
								saveFloat("Graphic", "depth_shadow_lights", App.depth.lights.value);
							drawDescription("3D: how many of the strongest lights cast shadows.", m_colors[Color::Gray], 12);
							drawSlider_m(float, "", App.depth.thickness, "%.0f", "", depth_thickness)
								saveFloat("Graphic", "depth_thickness", App.depth.thickness.value);
							drawDescription("3D: sprite thickness (walls 3x), game px.", m_colors[Color::Gray], 12);
						ImGui::EndDisabled();
						drawSlider_m(float, "", App.shadows.reach, "%.2f", "", shadows_reach)
							saveFloat("Graphic", "shadows_reach", App.shadows.reach.value);
						drawDescription("How far from a light shadows show, in light radii.", m_colors[Color::Gray], 12);
						drawCheckbox_m("Hide D2 Shadows", App.shadows.hide_d2, "Turn off the game's own shadows (skewed sprite shadows and the baked shadows of trees and buildings).", shadows_hide_d2)
							saveBool("Graphic", "shadows_hide_d2", App.shadows.hide_d2);
						drawSlider_m(float, "", App.shadows.contact, "%.2f", "", shadows_contact)
							saveFloat("Graphic", "shadows_contact", App.shadows.contact.value);
						drawDescription("Soft shadow right under characters' feet.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Ambient Occlusion##hdr")) {
					drawCheckbox_m("Enable AO", App.ao.active, "Shading under walls and props, and in cracks.", ao)
						saveBool("Graphic", "ao", App.ao.active);
					ImGui::BeginDisabled(!App.ao.active);
						drawSlider_m(float, "", App.ao.strength, "%.2f", "", ao_strength)
							saveFloat("Graphic", "ao_strength", App.ao.strength.value);
						drawDescription("Overall strength.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.ao.blur, "%.1f", "", ao_blur)
							saveFloat("Graphic", "ao_blur", App.ao.blur.value);
						drawDescription("Blur: softens contact edges and cracks (game px).", m_colors[Color::Gray], 12);
						drawSeparator();
						drawLabel("Contact Shading", m_colors[Color::Orange]);
						drawSlider_m(float, "", App.ao.contact, "%.2f", "", ao_contact)
							saveFloat("Graphic", "ao_contact", App.ao.contact.value);
						drawDescription("Darkness on the floor at the base of walls and props.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.ao.contact_length, "%.0f", "", ao_contact_length)
							saveFloat("Graphic", "ao_contact_length", App.ao.contact_length.value);
						drawDescription("Length: how far it reaches onto the floor (game px).", m_colors[Color::Gray], 12);
						drawSeparator();
						drawLabel("Cavity Shading", m_colors[Color::Orange]);
						drawSlider_m(float, "", App.ao.cavity, "%.2f", "", ao_cavity)
							saveFloat("Graphic", "ao_cavity", App.ao.cavity.value);
						drawDescription("Darkness of cracks, mortar and carvings.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.ao.cavity_radius, "%.1f", "", ao_cavity_radius)
							saveFloat("Graphic", "ao_cavity_radius", App.ao.cavity_radius.value);
						drawDescription("Radius: wider picks up broader grooves (game px).", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Bounced Light##hdr")) {
					drawCheckbox_m("Enable Bounced Light", App.gi.active, "Lit surfaces light their surroundings, tinted by their color.", gi)
						saveBool("Graphic", "gi", App.gi.active);
					ImGui::BeginDisabled(!App.gi.active);
						drawSlider_m(float, "", App.gi.strength, "%.2f", "", gi_strength)
							saveFloat("Graphic", "gi_strength", App.gi.strength.value);
						drawDescription("Strength of the bounced light.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.gi.reach, "%.1f", "", gi_reach)
							saveFloat("Graphic", "gi_reach", App.gi.reach.value);
						drawDescription("Reach, in light radii.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Wet Floors##hdr")) {
					drawCheckbox_m("Enable Wet Floors", App.wet.active, "Ground gets wet while it rains and reflects lights.", wet)
						saveBool("Graphic", "wet", App.wet.active);
					ImGui::BeginDisabled(!App.wet.active);
						drawSlider_m(float, "", App.wet.darken, "%.2f", "", wet_darken)
							saveFloat("Graphic", "wet_darken", App.wet.darken.value);
						drawDescription("How much darker wet ground gets.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.wet.reflections, "%.2f", "", wet_reflections)
							saveFloat("Graphic", "wet_reflections", App.wet.reflections.value);
						drawDescription("Brightness of light reflections.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.wet.length, "%.2f", "", wet_length)
							saveFloat("Graphic", "wet_length", App.wet.length.value);
						drawDescription("Length of the reflection streaks.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Ground Mist##hdr")) {
					drawCheckbox_m("Enable Ground Mist", App.fog.active, "A low, drifting cloud layer at the far edges; characters, walls and spells stick out of it.", fog)
						saveBool("Graphic", "fog", App.fog.active);
					ImGui::BeginDisabled(!App.fog.active);
						drawSlider_m(float, "", App.fog.density, "%.2f", "", fog_density)
							saveFloat("Graphic", "fog_density", App.fog.density.value);
						drawDescription("Thickness of the mist.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.fog.height, "%.0f", "", fog_height)
							saveFloat("Graphic", "fog_height", App.fog.height.value);
						drawDescription("Height of the layer (game px): taller buries more of a character.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.fog.start, "%.2f", "", fog_start)
							saveFloat("Graphic", "fog_start", App.fog.start.value);
						drawDescription("Where it starts: lower reaches closer to the middle of the screen.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Light Bloom##hdr")) {
					drawCheckbox_m("Enable Light Bloom", App.glow.active, "Glowing things (spells, fire, auras) bleed soft light around them, and lights glow in the ground mist.", glow)
						saveBool("Graphic", "glow", App.glow.active);
					ImGui::BeginDisabled(!App.glow.active);
						drawSlider_m(float, "", App.glow.strength, "%.2f", "", glow_strength)
							saveFloat("Graphic", "glow_strength", App.glow.strength.value);
						drawDescription("Brightness of the glow.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.glow.radius, "%.2f", "", glow_radius)
							saveFloat("Graphic", "glow_radius", App.glow.radius.value);
						drawDescription("How far it spreads.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.glow.halos, "%.2f", "", glow_halos)
							saveFloat("Graphic", "glow_halos", App.glow.halos.value);
						drawDescription("Glow of lights in the ground mist.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Sun & Moon##hdr")) {
					drawCheckbox_m("Enable Sun & Moon", App.sun.active, "Outdoors only (needs 3D Depth): a directional light that shapes daylight or moonlight, with traced shadows and drifting cloud shadows.", sun)
						saveBool("Graphic", "sun", App.sun.active);
					ImGui::BeginDisabled(!App.sun.active);
						drawSlider_m(float, "", App.sun.strength, "%.2f", "", sun_strength)
							saveFloat("Graphic", "sun_strength", App.sun.strength.value);
						drawDescription("How much it shapes the scene.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.sun.direction, "%.0f", "", sun_direction)
							saveFloat("Graphic", "sun_direction", App.sun.direction.value);
						drawDescription("Where it shines from, degrees: 0 right, 90 behind, 270 front.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.sun.elevation, "%.0f", "", sun_elevation)
							saveFloat("Graphic", "sun_elevation", App.sun.elevation.value);
						drawDescription("Height above the horizon: lower casts longer shadows.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.sun.clouds, "%.2f", "", sun_clouds)
							saveFloat("Graphic", "sun_clouds", App.sun.clouds.value);
						drawDescription("Cloud shadows drifting over the ground.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Distance Haze##hdr")) {
					drawCheckbox_m("Enable Distance Haze", App.haze.active, "Further away (up the screen) fades toward the air's color, layering the depth.", haze)
						saveBool("Graphic", "haze", App.haze.active);
					ImGui::BeginDisabled(!App.haze.active);
						drawSlider_m(float, "", App.haze.strength, "%.2f", "", haze_strength)
							saveFloat("Graphic", "haze_strength", App.haze.strength.value);
						drawDescription("Thickness of the haze.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.haze.start, "%.2f", "", haze_start)
							saveFloat("Graphic", "haze_start", App.haze.start.value);
						drawDescription("Where it starts: 0 bottom of the screen, 1 top.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Rim Light##hdr")) {
					drawCheckbox_m("Enable Rim Light", App.rim.active, "A thin bright edge on characters, lit by the lights around them; lifts them off the ground.", rim)
						saveBool("Graphic", "rim", App.rim.active);
					ImGui::BeginDisabled(!App.rim.active);
						drawSlider_m(float, "", App.rim.strength, "%.2f", "", rim_strength)
							saveFloat("Graphic", "rim_strength", App.rim.strength.value);
						drawDescription("Brightness of the edge.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.rim.width, "%.1f", "", rim_width)
							saveFloat("Graphic", "rim_width", App.rim.width.value);
						drawDescription("Width of the edge (game px).", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Depth Occlusion##hdr")) {
					drawCheckbox_m("Enable Depth Occlusion", App.ssao.active, "Ambient occlusion from the 3D depth (needs 3D Depth): characters against walls, props in corners, between legs and gear.", ssao)
						saveBool("Graphic", "ssao", App.ssao.active);
					ImGui::BeginDisabled(!App.ssao.active);
						drawSlider_m(float, "", App.ssao.strength, "%.2f", "", ssao_strength)
							saveFloat("Graphic", "ssao_strength", App.ssao.strength.value);
						drawDescription("Darkness of occluded spots.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.ssao.radius, "%.0f", "", ssao_radius)
							saveFloat("Graphic", "ssao_radius", App.ssao.radius.value);
						drawDescription("How far it looks (game px).", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Reflections##hdr")) {
					drawCheckbox_m("Enable Reflections", App.ssr.active, "Screen-space reflections on the floor (needs 3D Depth): wet ground mirrors walls and characters, dry ground has a sheen.", ssr)
						saveBool("Graphic", "ssr", App.ssr.active);
					ImGui::BeginDisabled(!App.ssr.active);
						drawSlider_m(float, "", App.ssr.strength, "%.2f", "", ssr_strength)
							saveFloat("Graphic", "ssr_strength", App.ssr.strength.value);
						drawDescription("Strength of the reflections.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.ssr.gloss, "%.2f", "", ssr_gloss)
							saveFloat("Graphic", "ssr_gloss", App.ssr.gloss.value);
						drawDescription("Sheen of dry floors (wet ones always mirror).", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Specular Highlights##hdr")) {
					drawCheckbox_m("Enable Specular Highlights", App.specular.active, "Shiny highlights of the lights on bumps and edges (needs 3D Depth); stronger on wet ground.", specular)
						saveBool("Graphic", "specular", App.specular.active);
					ImGui::BeginDisabled(!App.specular.active);
						drawSlider_m(float, "", App.specular.strength, "%.2f", "", specular_strength)
							saveFloat("Graphic", "specular_strength", App.specular.strength.value);
						drawDescription("Brightness of the highlights.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.specular.shininess, "%.0f", "", specular_shininess)
							saveFloat("Graphic", "specular_shininess", App.specular.shininess.value);
						drawDescription("Higher = smaller, sharper highlights.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Act Colors##hdr")) {
					drawCheckbox_m("Enable Act Colors", App.air.active, "Mist and haze take each act's air color (sand, swamp, embers, cold); caves get thicker mist.", air)
						saveBool("Graphic", "air", App.air.active);
					ImGui::BeginDisabled(!App.air.active);
						drawSlider_m(float, "", App.air.strength, "%.2f", "", air_strength)
							saveFloat("Graphic", "air_strength", App.air.strength.value);
						drawDescription("How strongly the act colors the air.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.air.cave_mist, "%.2f", "", air_cave_mist)
							saveFloat("Graphic", "air_cave_mist", App.air.cave_mist.value);
						drawDescription("Indoors: denser mist reaching further in.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Rounded Characters##hdr")) {
					drawCheckbox_m("Enable Rounded Characters", App.round.active, "Characters and props are shaded as rounded bodies: lights brighten the side facing them, the other side falls dark.", round)
						saveBool("Graphic", "round", App.round.active);
					ImGui::BeginDisabled(!App.round.active);
						drawSlider_m(float, "", App.round.strength, "%.2f", "", round_strength)
							saveFloat("Graphic", "round_strength", App.round.strength.value);
						drawDescription("How round they look.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.round.reach, "%.1f", "", round_reach)
							saveFloat("Graphic", "round_reach", App.round.reach.value);
						drawDescription("How far in from the outline the rounding reaches (game px).", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Light Shafts##hdr")) {
					drawCheckbox_m("Enable Light Shafts", App.shafts.active, "The air around lights glows, cut into beams by walls and characters (needs 3D Depth).", shafts)
						saveBool("Graphic", "shafts", App.shafts.active);
					ImGui::BeginDisabled(!App.shafts.active);
						drawSlider_m(float, "", App.shafts.strength, "%.2f", "", shafts_strength)
							saveFloat("Graphic", "shafts_strength", App.shafts.strength.value);
						drawDescription("Thickness of the lit air.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.shafts.sun, "%.2f", "", shafts_sun)
							saveFloat("Graphic", "shafts_sun", App.shafts.sun.value);
						drawDescription("Sun shafts outdoors.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Floating Particles##hdr")) {
					drawCheckbox_m("Enable Floating Particles", App.particles.active, "Dust and sparks drifting in the light, fireflies outdoors at night (needs 3D Depth).", particles)
						saveBool("Graphic", "particles", App.particles.active);
					ImGui::BeginDisabled(!App.particles.active);
						drawSlider_m(float, "", App.particles.density, "%.2f", "", particles_density)
							saveFloat("Graphic", "particles_density", App.particles.density.value);
						drawDescription("How many.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.particles.brightness, "%.2f", "", particles_brightness)
							saveFloat("Graphic", "particles_brightness", App.particles.brightness.value);
						drawDescription("How bright they get in the light.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.particles.fireflies, "%.2f", "", particles_fireflies)
							saveFloat("Graphic", "particles_fireflies", App.particles.fireflies.value);
						drawDescription("Fireflies outdoors at night.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Player Light##hdr")) {
					drawCheckbox_m("Enable Player Light", App.player_light.active, "You carry a warm light that lights the area around you and casts shadows (with Light Shadows on).", player_light)
						saveBool("Graphic", "player_light", App.player_light.active);
					ImGui::BeginDisabled(!App.player_light.active);
						drawSlider_m(float, "", App.player_light.strength, "%.2f", "", player_light_strength)
							saveFloat("Graphic", "player_light_strength", App.player_light.strength.value);
						drawDescription("Brightness of your light.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.player_light.radius, "%.0f", "", player_light_radius)
							saveFloat("Graphic", "player_light_radius", App.player_light.radius.value);
						drawDescription("Reach of your light (game px).", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("Water##hdr")) {
					drawCheckbox_m("Enable Water", App.water.active, "Ripples, reflections and highlights on water (needs 3D Depth).", water)
						saveBool("Graphic", "water", App.water.active);
					ImGui::BeginDisabled(!App.water.active);
						drawSlider_m(float, "", App.water.strength, "%.2f", "", water_strength)
							saveFloat("Graphic", "water_strength", App.water.strength.value);
						drawDescription("Strength of the ripples and reflections.", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.water.size, "%.0f", "", water_size)
							saveFloat("Graphic", "water_size", App.water.size.value);
						drawDescription("Ripple size (game px).", m_colors[Color::Gray], 12);
						drawSlider_m(float, "", App.water.speed, "%.2f", "", water_speed)
							saveFloat("Graphic", "water_speed", App.water.speed.value);
						drawDescription("Ripple speed.", m_colors[Color::Gray], 12);
					ImGui::EndDisabled();
				}
				if (ImGui::CollapsingHeader("3D Depth##hdr")) {
					drawCheckbox_m("3D Point Lights", App.depth.active, "Fake depth from sprite feet and wall bases: pools under lights, walls lit on the facing side, Light Shadows traced for every light.", depth)
						saveBool("Graphic", "depth", App.depth.active);
					ImGui::BeginDisabled(!App.depth.active);
						drawSlider_m(float, "", App.depth.fog, "%.2f", "", depth_fog)
							saveFloat("Graphic", "depth_fog", App.depth.fog.value);
						drawDescription("Depth darkening: further away (up the screen) is darker.", m_colors[Color::Gray], 12);
						drawCheckbox_m("Show Depth", App.depth.debug, "Debug view: floor grey, sprites orange, walls blue/green; brighter = higher, darker = further.", depth_debug);
					ImGui::EndDisabled();
				}
				ImGui::EndDisabled();
			childEnd();
			ImGui::EndDisabled();
			ImGui::EndDisabled();
			tabEnd();
		}
		if (tabBegin("Features", 2, &active_tab)) {
			childBegin("##w5", true);
			drawCheckbox_m("HD Cursor", App.hd_cursor, "High-definition in game & menu screen cursor.", hd_cursor)
				saveBool("Feature", "hd_cursor", App.hd_cursor);
			drawSeparator();
			drawCheckbox_m("HD Text", App.hd_text.active, "High-definition ingame texts. Use at your own risk.", hd_text)
			{
				d2::patch_hd_text->toggle(App.hd_text.active);
				saveBool("Feature", "hd_text", App.hd_text.active);
			}
			ImGui::BeginDisabled(!App.hd_text.active);
				ImGui::BeginDisabled(ISHDTEXT());
					drawSlider_m(float, "", App.hd_text.scale, "%.3f", "Global scale for HD text.", hd_text_scale)
						saveFloat("Feature", "hd_text_scale", App.hd_text.scale.value);
					if (App.hd_text.active)
						modules::HDText::Instance().updateFontSize();
				ImGui::EndDisabled();
				ImGui::Spacing();
				ImGui::Spacing();
				ImGui::SameLine(20.0f);
				drawCheckbox_m("Apply graphical filter to text", App.hd_text.apply_filters, "On: shaders and color grading affect HD text. Off: sharp labels, still covered by HUD.", hd_text_apply_filters)
					saveBool("Feature", "hd_text_apply_filters", App.hd_text.apply_filters);
			ImGui::EndDisabled();
			drawSeparator();
			ImGui::BeginDisabled(!ISGLIDE3X() || !App.mini_map.available);
				drawCheckbox_m("Mini Map", App.mini_map.active, "Always on minimap widget.", mini_map)
				{
					d2::patch_minimap->toggle(App.mini_map.active);
					saveBool("Feature", "mini_map", App.mini_map.active);
				}
				ImGui::BeginDisabled(!App.mini_map.active);
					ImGui::Spacing();
					ImGui::Spacing();
					ImGui::SameLine(20.0f);
					drawCheckbox_m("Text over map", App.mini_map.text_over, "", mini_map_text_over)
						saveBool("Feature", "mini_map_text_over", App.mini_map.text_over);
					ImGui::Dummy({ 0.0f, 2.0f });
					drawSlider_m(int, "", App.mini_map.width, "%d", "Minimap width.", mini_map_width_val)
						saveInt("Feature", "mini_map_width", App.mini_map.width.value);
					drawSlider_m(int, "", App.mini_map.height, "%d", "Minimap height.", mini_map_height_val)
						saveInt("Feature", "mini_map_height", App.mini_map.height.value);
					if (App.mini_map.active)
						modules::MiniMap::Instance().resize();
				ImGui::EndDisabled();
			ImGui::EndDisabled();
			/*drawSeparator();
			ImGui::BeginDisabled(true);
				drawCheckbox_m("HD Orbs", App.hd_orbs.active, "High-definition life & mana orbs. (coming soon)", hd_orbs)
					saveBool("Feature", "hd_orbs", App.hd_orbs.active);
				ImGui::Spacing();
				ImGui::Spacing();
				ImGui::SameLine(36.0f);
				ImGui::BeginDisabled(!App.hd_orbs.active);
					drawCheckbox_m("Centered", App.hd_orbs.centered, "", hd_orbs_centered)
						saveBool("Feature", "hd_orbs_centered", App.hd_orbs.centered);
				ImGui::EndDisabled();
			ImGui::EndDisabled();*/
			childSeparator("##w6");
			ImGui::BeginDisabled(App.d2fps_mod);
				drawCheckbox_m("Motion Prediction", App.motion_prediction, "D2DX's motion prediction feature.", motion_prediction)
				{
					modules::MotionPrediction::Instance().toggle(App.motion_prediction);
					saveBool("Feature", "motion_prediction", App.motion_prediction);
				}
			ImGui::EndDisabled();
			drawSeparator();
			drawCheckbox_m("Skip Intro", App.skip_intro, "Auto skip intro videos on launch.", skip_intro)
				saveBool("Feature", "skip_intro", App.skip_intro);
			drawSeparator();
			drawCheckbox_m("No Pickup", App.no_pickup, "Auto /nopickup option on launch (exclude 1.09d).", no_pickup)
				saveBool("Feature", "no_pickup", App.no_pickup);
			drawSeparator();
			drawCheckbox_m("Show Item Quantity", App.show_item_quantity, "Show item quantity on bottom left corner of icon.", show_item_quantity)
				saveBool("Feature", "show_item_quantity", App.show_item_quantity);
			drawSeparator();
			drawCheckbox_m("Show FPS", App.show_fps, "FPS Counter on bottom center.", show_fps)
				saveBool("Feature", "show_fps", App.show_fps);
			childEnd();
			tabEnd();
		}
#ifdef _HDTEXT
		if (tabBegin("HD Text", 3, &active_tab)) {
			ImGuiIO& io = ImGui::GetIO();
			ImGui::PushFont(io.Fonts->Fonts[0]);
			m_ignore_font = true;
			drawCombo_m("", App.hdt.fonts, "", "", 17, hdt_fonts)
			{
				const auto font_id = (uint32_t)App.hdt.fonts.items[App.hdt.fonts.selected].value;
				modules::HDText::Instance().getFont(font_id)->getMetrics();
			}
			drawSeparator();
			childBegin("##hdt0", true);
			drawSlider_m(float, "Font Size", App.hdt.size, "%.3f", "", hdt_size);
			drawSlider_m(float, "Font Weight", App.hdt.weight, "%.3f", "", hdt_weight);
			drawSlider_m(float, "Letter Spacing", App.hdt.letter_spacing, "%.3f", "", hdt_letter_spacing);
			drawSlider_m(float, "Line Height", App.hdt.line_height, "%.3f", "", hdt_line_height);
			drawSlider_m(float, "Shadow Intensity", App.hdt.shadow_intensity, "%.3f", "", hdt_shadow_intensity);
			drawSlider_m(float, "Text Offset (X Coordinate)", App.hdt.offset_x, "%.3f", "", hdt_offset_x);
			drawSlider_m(float, "Text Offset (Y Coordinate)", App.hdt.offset_y, "%.3f", "", hdt_offset_y);
			drawSlider_m(float, "Symbol Offset (Y Coordinate)", App.hdt.symbol_offset, "%.3f", "", hdt_symbol_offset);
			childSeparator("##hdt1");
			ImGui::BeginDisabled(App.game.screen != GameScreen::InGame);
			drawCheckbox_m("Show sample text", App.hdt.show_sample, "", hdt_show_sample);
			ImGui::EndDisabled();
			drawSeparator();
			const auto font_id = (uint32_t)App.hdt.fonts.items[App.hdt.fonts.selected].value;
			const auto font = modules::HDText::Instance().getFont(font_id);
			font->updateMetrics();
			char result[2100] = { "" };
			const auto& str = modules::HDText::Instance().getAllFontMetricString();
			strcpy_s(result, str.c_str());
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 8.0f, 7.0f });
			ImGui::SetNextItemWidth(ImGui::GetWindowContentRegionWidth());
			ImGui::InputTextMultiline("##result", result, IM_ARRAYSIZE(result), { 0, 249 }, ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_NoHorizontalScroll);
			ImGui::PopStyleVar();
			if (ImGui::Button("Copy Text"))
				ImGui::SetClipboardText(result);
			childEnd();
			m_ignore_font = false;
			ImGui::PopFont();
			tabEnd();
		}
#endif
#ifdef _DEBUG
		if (tabBegin("Debug", 3, &active_tab)) {
			ImGuiIO& io = ImGui::GetIO();
			ImGui::PushFont(io.Fonts->Fonts[0]);
			ImGui::Checkbox("Check6", (bool*)(&App.var[6]));
			ImGui::PopFont();
			tabEnd();
		}
#endif
		ImGui::EndTabBar();
	}
	ImGui::PopFont();
	ImGui::End();

	// clang-format on
	if (!m_visible)
		m_closing = true;

	App.context->imguiRender();
}

bool Menu::tabBegin(const char* title, int tab_num, int* active_tab)
{
	static const ImVec4 inactive_col = ImColor(100, 100, 100, 200);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 16.0f, 10.0f });
	ImGui::PushStyleColor(ImGuiCol_Text, tab_num == *active_tab ? m_colors[Color::Orange] : inactive_col);
	bool ret = ImGui::BeginTabItem(title);
	ImGui::PopStyleColor();
	ImGui::PopStyleVar();
	if (ret) {
		*active_tab = tab_num;
		drawSeparator(2.0f, 0.0f);
	}
	return ret;
}

void Menu::tabEnd()
{
	ImGui::EndTabItem();
}

void Menu::childBegin(const char* id, bool half_width, bool with_nav)
{
	ImVec2 size = { 0.0f, with_nav ? -60.0f : 0.0f };
	if (half_width)
		size.x = ImGui::GetWindowContentRegionWidth() / 2.0f - 8.0f;

	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 0.0f, 0.0f });
	ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
	ImGui::BeginChildFrame(ImGui::GetID(id), size, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground);
	ImGui::PopStyleVar(3);
}

void Menu::childSeparator(const char* id, bool with_nav)
{
	childEnd();
	ImGui::SameLine(0.0f, 16.0f);
	childBegin(id, true, with_nav);
}

void Menu::childEnd()
{
	ImGui::EndChildFrame();
}

bool Menu::drawNav(const char* btn_label)
{
	static bool ret = false;
	const ImVec4 sep_col = ImColor(40, 40, 40);
	ImGui::PushStyleColor(ImGuiCol_Separator, sep_col);
	ImGui::PushStyleColor(ImGuiCol_Text, m_colors[Color::Orange]);
	drawSeparator(6.0f);
	ImGui::Dummy({ ImGui::GetWindowContentRegionWidth() - 200.0f, 0.0f });
	ImGui::SameLine();
	ret = ImGui::Button(btn_label, { 192.0f, 36.0f });
	ImGui::PopStyleColor(2);
	return ret;
}

bool Menu::drawCheckbox(const char* title, bool* option, const char* desc, bool* opt)
{
	ImGui::PushStyleColor(ImGuiCol_Text, m_colors[Color::Orange]);
	if (!m_ignore_font)
		ImGui::PushFont(m_fonts[17]);
	ImGui::Checkbox(title, option);
	if (!m_ignore_font)
		ImGui::PopFont();
	ImGui::PopStyleColor();
	drawDescription(desc, m_colors[Color::Gray]);

	if (*option != *opt) {
		*opt = *option;
		return true;
	}
	return false;
}

template <typename T>
bool Menu::drawCombo(const char* title, Select<T>* select, const char* desc, bool have_btn, int* opt, int size)
{
	bool ret = false;

	drawLabel(title, m_colors[Color::Orange], 17);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 8.0f, 5.0f });
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0.0f, 8.0f });
	if (!m_ignore_font)
		ImGui::PushFont(m_fonts[size]);
	ImGui::SetNextItemWidth(ImGui::GetWindowContentRegionWidth() - (have_btn ? 104.0f : 0.0f));
	auto& selected = select->items[select->selected];
	if (ImGui::BeginCombo(("##" + std::string(title)).c_str(), selected.name.c_str(), ImGuiComboFlags_PopupAlignLeft | ImGuiComboFlags_HeightLargest)) {
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, { 8.0f, 8.0f });
		for (size_t i = 0; i < select->items.size(); i++) {
			const bool is_selected = (select->selected == i);
			if (is_selected)
				ImGui::PushStyleColor(ImGuiCol_Text, m_colors[Color::Orange]);
			if (ImGui::Selectable(select->items[i].name.c_str(), is_selected)) {
				select->selected = i;
				if (select->selected != *opt) {
					*opt = select->selected;
					ret = true;
				}
			}
			if (is_selected) {
				ImGui::SetItemDefaultFocus();
				ImGui::PopStyleColor();
			}
		}
		ImGui::PopStyleVar();
		ImGui::EndCombo();
	}
	if (!m_ignore_font)
		ImGui::PopFont();
	ImGui::PopStyleVar(2);
	drawDescription(desc, m_colors[Color::Gray]);
	return ret;
}

void Menu::drawInput2(const std::string& id, const char* desc, glm::ivec2* input, glm::ivec2 min, glm::ivec2 max)
{
	float width = ImGui::GetWindowContentRegionWidth() / 2 - 2.0f;
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 8.0f, 5.0f });
	ImGui::PushFont(m_fonts[17]);
	ImGui::SetNextItemWidth(width);
	ImGui::InputInt((id + "x").c_str(), &input->x, 0, 0);
	ImGui::SameLine(0.0f, 4.0f);
	ImGui::SetNextItemWidth(width);
	ImGui::InputInt((id + "y").c_str(), &input->y, 0, 0);
	ImGui::PopFont();
	ImGui::PopStyleVar();
	drawDescription(desc, m_colors[Color::Gray]);

	if (input->x < min.x)
		input->x = min.x;
	if (input->x > max.x)
		input->x = max.x;

	if (input->y < min.y)
		input->y = min.y;
	if (input->y > max.y)
		input->y = max.y;
}

template <typename T>
bool Menu::drawSlider(const std::string& id, const char* title, Range<T>* range, const char* format, const char* desc, T* opt)
{
	drawLabel(title, m_colors[Color::Orange]);
	ImGuiDataType type = strcmp(typeid(T).name(), "int") == 0 ? ImGuiDataType_S32 : ImGuiDataType_Float;
	ImGui::SetNextItemWidth(80.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 4.0f, 3.0f });
	if (!m_ignore_font)
		ImGui::PushFont(m_fonts[15]);
	ImGui::InputScalar(("##" + id).c_str(), type, &range->value, 0, 0, format);
	ImGui::SameLine(0.0f, 4.0f);
	ImGui::SetNextItemWidth(ImGui::GetWindowContentRegionWidth() - 84.0f);
	ImGui::SliderScalar(id.c_str(), type, &range->value, &range->min, &range->max, "", ImGuiSliderFlags_NoInput);
	if (!m_ignore_font)
		ImGui::PopFont();
	ImGui::PopStyleVar();
	drawDescription(desc, m_colors[Color::Gray]);

	if (range->value < range->min)
		range->value = range->min;
	if (range->value > range->max)
		range->value = range->max;

	if (range->value != *opt && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
		*opt = range->value;
		return true;
	}
	return false;
}

bool Menu::drawButton(const char* label, const ImVec2& btn_size, int size)
{
	bool ret = false;

	ImGui::PushStyleColor(ImGuiCol_Text, m_colors[Color::Orange]);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 8.0f, 5.0f });
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0.0f, 8.0f });
	if (!m_ignore_font)
		ImGui::PushFont(m_fonts[size]);
	if (ImGui::Button(label, btn_size))
		ret = true;
	if (!m_ignore_font)
		ImGui::PopFont();
	ImGui::PopStyleVar(2);
	ImGui::PopStyleColor();
	return ret;
}

void Menu::drawSeparator(float y_padd, float alpha)
{
	ImGui::Dummy({ 0.0f, y_padd - 1.0f });
	ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, { 0.0f, 0.0f });
	ImGui::Separator();
	ImGui::PopStyleVar(2);
	ImGui::Dummy({ 0.0f, y_padd });
}

void Menu::drawLabel(const char* title, const ImVec4& color, int size)
{
	if (!title || !title[0] || title[0] == ' ')
		return;

	if (!m_ignore_font)
		ImGui::PushFont(m_fonts[size]);
	ImGui::PushStyleColor(ImGuiCol_Text, color);
	ImGui::Text(title);
	ImGui::PopStyleColor();
	if (!m_ignore_font)
		ImGui::PopFont();
}

void Menu::drawDescription(const char* desc, const ImVec4& color, int size)
{
	if (!desc || !desc[0])
		return;

	if (!m_ignore_font)
		ImGui::PushFont(m_fonts[size]);
	ImGui::PushStyleColor(ImGuiCol_Text, color);
	ImGui::Text(desc);
	ImGui::PopStyleColor();
	if (!m_ignore_font)
		ImGui::PopFont();
}

}