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
#include "funcs.h"
#include "common.h"
#include "helpers.h"
#include "modules/hd_text.h"
#include "modules/motion_prediction.h"
#include "stubs.h"

namespace d2gl::d2 {

uint32_t mpqLoad(const char* mpqfile)
{
	if (isVer(V_114d))
		return ((mpqLoad_114_t)mpqLoad_Fn)(mpqfile, 0, 0, 0);
	else if (isVerMin(V_111))
		return mpqLoadStub("d2gl.dll", mpqfile, "d2gl", 0, 0);

	return ((mpqLoad_110_t)mpqLoad_Fn)("d2gl.dll", mpqfile, 0, 0, 0, 0, 0);
}

glm::ivec2 getCursorPos()
{
	if (App.game.screen == GameScreen::InGame)
		return { *mouse_x, *mouse_y };

	return { *mouse_x_menu, *mouse_y_menu };
}

bool isPerspective()
{
	const bool available = *(bool*)(perspective + 4);
	return *perspective && available;
}

bool isEscMenuOpen()
{
	const bool control = *(bool*)(esc_menu_open + 8);
	return *esc_menu_open || control;
}

// A menu drawn over the world whose clicks aren't world clicks: NPC menu (8), skill picker (3), help screen (0x21).
// esc_menu_open is entry 9 of D2Client's UI state table (one dword per UI window).
bool isWorldMenuOpen()
{
	const uint32_t* ui = (const uint32_t*)esc_menu_open - 9;
	return ui[0x03] || ui[0x08] || ui[0x21];
}

bool isLangCJK(uint32_t lang_id)
{
	return lang_id == LANG_JPN || lang_id == LANG_KOR || lang_id == LANG_CHI;
}

UnitAny* getPlayerUnit()
{
	return (UnitAny*)*(uintptr_t*)player_unit;
}

UnitAny* findUnit(uint32_t type_id)
{
	const uint32_t unit_id = type_id & 0x00FFFFFF;
	const uint32_t unit_type = type_id >> 24;

	auto unit = findUnitClient(unit_id, unit_type);
	if (unit)
		return unit;

	return findUnitServer(unit_id, unit_type);
}

DWORD getUnitID(UnitAny* unit)
{
	return isVer(V_109d) ? unit->v109.dwUnitId : unit->v110.dwUnitId;
}

DWORD getUnitFlag(UnitAny* unit)
{
	return isVer(V_109d) ? unit->v109.dwFlags : unit->v110.dwFlags;
}

Path* getUnitPath(UnitAny* unit)
{
	return isVer(V_109d) ? unit->v109.pPath : unit->v110.pPath;
}

StaticPath* getUnitStaticPath(UnitAny* unit)
{
	return isVer(V_109d) ? unit->v109.pStaticPath : unit->v110.pStaticPath;
}

uint32_t getUnitStat(UnitAny* unit, uint32_t stat)
{
	return isVer(V_109d) ? ((getUnitStat109d_t)getUnitStat_Fn)(unit, stat) : getUnitStat_Fn(unit, stat, 0);
}

UnitAny* getSelectedItem()
{
	return (UnitAny*)*(uintptr_t*)selected_item;
}

bool isUnitDead(UnitAny* unit)
{
	return unit && (d2::getUnitFlag(unit) & 0x10000);
}

char* getPlayerName(UnitAny* unit)
{
	return (char*)(isVer(V_109d) ? unit->v109.pPlayerData->szName : unit->v110.pPlayerData->szName);
}

MonsterType getMonsterType(UnitAny* unit)
{
	if (isVer(V_109d)) {
		if (unit->v109.pMonsterData->fChamp)
			return MonsterType::Champion;
		else if (unit->v109.pMonsterData->fBoss)
			return MonsterType::Boss;
	} else {
		if (unit->v110.pMonsterData->fSuperUniq)
			return MonsterType::SuperUnique;
		else if (unit->v110.pMonsterData->fChamp || unit->v110.pMonsterData->fPossesed || unit->v110.pMonsterData->fGhostly)
			return MonsterType::Champion;
		else if (unit->v110.pMonsterData->fBoss)
			return MonsterType::Boss;
	}

	return MonsterType::Normal;
}

wchar_t* getMonsterName(UnitAny* unit)
{
	return isVer(V_109d) ? unit->v109.pMonsterData->wName : unit->v110.pMonsterData->wName;
}

bool isMercUnit(UnitAny* unit)
{
	if (unit->dwType != d2::UnitType::Monster || isVer(V_109d))
		return false;

	return unit->v110.dwClassId == MERC_A1 || unit->v110.dwClassId == MERC_A2 || unit->v110.dwClassId == MERC_A3 || unit->v110.dwClassId == MERC_A4 || unit->v110.dwClassId == MERC_A5;
}

ItemQuality getItemQuality(UnitAny* unit)
{
	return isVer(V_109d) ? unit->v109.pItemData->dwQuality : unit->v110.pItemData->dwQuality;
}

BYTE getItemLocation(UnitAny* unit)
{
	return isVer(V_109d) ? unit->v109.pItemData->ItemLocation : unit->v110.pItemData->ItemLocation;
}

CellFile* getCellFile(CellContext* cell)
{
	if (isVerMin(V_113c))
		return cell->v113.pCellFile;
	else if (isVer(V_112))
		return cell->v112.pCellFile;
	else if (isVerMin(V_111))
		return cell->v111.pCellFile;
	return cell->v109.pCellFile;
}

DWORD getCellNo(CellContext* cell)
{
	if (isVerMin(V_113c))
		return cell->v113.nCellNo;
	else if (isVer(V_112))
		return cell->v112.nCellNo;
	else if (isVerMin(V_111))
		return cell->v111.nCellNo;
	return cell->v109.nCellNo;
}

void gameDrawBegin()
{
	if (App.game.screen == GameScreen::Loading || App.game.screen == GameScreen::Menu)
		App.game.screen = GameScreen::InGame;
}

void automapDrawBegin()
{
	App.game.draw_stage = DrawStage::Map;
	App.context->onStageChange();
}

void automapDrawEnd()
{
	App.game.draw_stage = DrawStage::HUD;
	App.context->onStageChange();
}

void uiDrawBegin()
{
	App.game.draw_stage = DrawStage::UI;
	App.context->onStageChange();
}

void uiDrawCursorItem()
{
	App.game.draw_stage = DrawStage::CursorItem;
	App.context->onStageChange();
}

void __cdecl Sgd2fr_D2Client_SetTileCullingBound(CullingSpec* culling_spec, int left, int top, int right, int bottom)
{
	if (culling_spec == NULL) {
		return;
	}

	SetRect(&culling_spec->draw_window_rect, left, top, right, bottom); // the view window: its corner is the draw origin

	RECT* tile_culling_rect = &culling_spec->tile_culling_window;
	SetRect(tile_culling_rect, -160, -160, 1024 + 160, 768 + 160);
	// if (GetIsPerspectiveModeEnabled()) {
	//	tile_culling_rect->top -= 160;
	//	tile_culling_rect->left -= 320;
	//	tile_culling_rect->right += 320;
	// }

	culling_spec->flags |= 0x1;
}

void uiDrawEnd()
{
	App.game.draw_stage = DrawStage::Cursor;
	App.context->onStageChange();
}

// TAA: how far the unit being drawn moved on screen since the last frame (game px, camera scroll included).
// (0, 0) means unknown: the pixel then follows the camera like the static world. A unit standing still on screen
// (the player while the camera follows) gets a tiny non-zero motion so it isn't treated as world.
static glm::vec2 unitMotion(glm::ivec2 pos)
{
	struct Track {
		glm::ivec2 prev = { 0, 0 }, pos = { 0, 0 };
		uint32_t frame = 0;
		bool valid = false;
	};
	static std::unordered_map<const void*, Track> tracks;
	if (!TEMPORAL() || !currently_drawing_unit || App.game.draw_stage != DrawStage::World || App.game.screen != GameScreen::InGame)
		return { 0.0f, 0.0f };
	const uint32_t f = App.context->getFrameCount();
	if (tracks.size() > 4096)
		for (auto it = tracks.begin(); it != tracks.end();)
			it = it->second.frame + 2 < f ? tracks.erase(it) : std::next(it);
	Track& t = tracks[currently_drawing_unit];
	if (t.frame != f) { // first layer of the unit this frame; the others share its anchor
		t.valid = t.frame != 0 && t.frame + 1 == f;
		t.prev = t.pos;
		t.pos = pos;
		t.frame = f;
	}
	if (!t.valid)
		return { 0.0f, 0.0f };
	const glm::vec2 d = glm::vec2(t.pos - t.prev);
	return (d.x == 0.0f && d.y == 0.0f) ? glm::vec2(1.0f / 16.0f, 0.0f) : d;
}

// Smoothing uploads leave this much of the per-frame upload buffer to the game's own textures (UI drawn last).
static constexpr uint32_t ANIM_UPLOAD_RESERVE = 4 * 1024 * 1024;

// Unit layers (body parts, gear) start animation interpolation tracking; the previous frame's pixels are
// queued into their history slot of the glide texture array.
static void interpBegin(CellContext* cell, glm::ivec2 pos)
{
	if (!ISGLIDE3X() || !App.anim_interp.active || !currently_drawing_unit || App.game.draw_stage != DrawStage::World || App.game.screen != GameScreen::InGame)
		return;
	auto& ai = AnimInterp::Instance();
	ai.begin(currently_drawing_unit, getCellFile(cell), getCellNo(cell), pos, App.context->getFrameCount());
	if (ai.pending_upload >= 0) {
		const int s = ai.pending_upload;
		if (!App.context->getCommandBuffer()->textureUpdate(ai.upload_buf, (uint16_t)(AnimInterp::FIRST_LAYER + s / 4), { 256, 256 }, { (uint16_t)((s & 1) * 256), (uint16_t)(((s >> 1) & 1) * 256) }, ANIM_UPLOAD_RESERVE)) {
			ai.slot_owner[s] = 0; // no room this frame: this layer isn't smoothed until its next frame change
			ai.cur->slot = -1;
			ai.vp.active = false;
		}
	}
}

static void interpEnd()
{
	auto& ai = AnimInterp::Instance();
	AnimInterp::Layer* layer = ai.cur; // end() clears cur
	if (!layer)
		return;
	ai.end();
	if (ai.pending_flow >= 0) {
		const int s = ai.pending_flow;
		if (!App.context->getCommandBuffer()->textureUpdate(ai.flow_out.data(), (uint16_t)(AnimInterp::FLOW_LAYER + s / 128), { AnimInterp::GRID * 2, AnimInterp::GRID },
				{ (uint16_t)((s % 8) * 64), (uint16_t)(((s / 8) % 16) * 32) }, ANIM_UPLOAD_RESERVE))
			layer->flow_key = 0; // no room: match and upload again next draw
		ai.pending_flow = -1;
	}
}

void __stdcall drawImageHooked(CellContext* cell, int x, int y, uint32_t gamma, int draw_mode, uint8_t* palette)
{
	if (App.hd_cursor && App.game.draw_stage >= DrawStage::Cursor)
		return;

	if (App.game.draw_stage == DrawStage::Map) {
		App.game.draw_stage = DrawStage::Map2;
		App.context->onStageChange();
	}

	if (modules::HDText::Instance().drawImage(cell, x, y, draw_mode)) {
		const auto pos = modules::MotionPrediction::Instance().drawImage(x, y, D2DrawFn::Image, gamma, draw_mode);
		App.game.draw_anchor = pos;
		App.game.draw_motion = unitMotion(pos);
		App.game.anchor_valid = true;
		interpBegin(cell, pos);
		drawImage(cell, pos.x, pos.y, gamma, draw_mode, palette);
		interpEnd();
		App.game.anchor_valid = false;
	}

	modules::HDText::drawItemQuantity(true);
}

void __stdcall drawPerspectiveImageHooked(CellContext* cell, int x, int y, uint32_t gamma, int draw_mode, int screen_mode, uint8_t* palette)
{
	if (App.game.draw_stage == DrawStage::Map) {
		App.game.draw_stage = DrawStage::Map2;
		App.context->onStageChange();
	}

	const auto pos = modules::MotionPrediction::Instance().drawImage(x, y, D2DrawFn::PerspectiveImage);
	drawPerspectiveImage(cell, pos.x, pos.y, gamma, draw_mode, screen_mode, palette);
}

void __stdcall drawShiftedImageHooked(CellContext* cell, int x, int y, uint32_t gamma, int draw_mode, int global_palette_shift)
{
	if (modules::HDText::Instance().drawShiftedImage(cell, x, y)) {
		auto pos = modules::MotionPrediction::Instance().drawImage(x, y, D2DrawFn::ShiftedImage);
		App.game.draw_anchor = pos;
		App.game.draw_motion = unitMotion(pos);
		App.game.anchor_valid = true;
		interpBegin(cell, pos);
		drawShiftedImage(cell, pos.x, pos.y, gamma, draw_mode, global_palette_shift);
		interpEnd();
		App.game.anchor_valid = false;
	}
}

void __stdcall drawVerticalCropImageHooked(CellContext* cell, int x, int y, int skip_lines, int draw_lines, int draw_mode)
{
	if (App.game.draw_stage == DrawStage::Map) {
		App.game.draw_stage = DrawStage::Map2;
		App.context->onStageChange();
	}

	if (modules::HDText::Instance().isActive() && App.game.draw_stage >= DrawStage::UI) {
		if (y < 150 || (*d2::screen_shift >= SCREENPANEL_LEFT && y < (int)*d2::screen_height - 100 && x < (int)*d2::screen_width / 2))
			return;
	}

	const auto pos = modules::MotionPrediction::Instance().drawImage(x, y, D2DrawFn::VerticalCropImage);
	drawVerticalCropImage(cell, pos.x, pos.y, skip_lines, draw_lines, draw_mode);
}

void __stdcall drawClippedImageHooked(CellContext* cell, int x, int y, void* crop_rect, int draw_mode)
{
	const auto pos = modules::MotionPrediction::Instance().drawImage(x, y, D2DrawFn::ClippedImage);
	drawClippedImage(cell, pos.x, pos.y, crop_rect, draw_mode);
}

void __stdcall drawImageFastHooked(CellContext* cell, int x, int y, uint8_t palette_index)
{
	if (App.game.draw_stage == DrawStage::Map) {
		App.game.draw_stage = DrawStage::Map2;
		App.context->onStageChange();
	}

	const auto pos = modules::MotionPrediction::Instance().drawImage(x, y, D2DrawFn::ImageFast);
	drawImageFast(cell, pos.x, pos.y, palette_index);
}

// The game's own shadows give way to the light shadows (hide_d2).
static bool hideD2Shadows()
{
	return ISGLIDE3X() && App.hd2d && App.lighting.active && App.shadows.active && App.shadows.hide_d2 && App.game.screen == GameScreen::InGame;
}

void __stdcall drawShadowHooked(CellContext* cell, int x, int y)
{
	const auto pos = modules::MotionPrediction::Instance().drawImage(x, y, D2DrawFn::Shadow);
	if (hideD2Shadows())
		return;
	App.game.draw_class = 4;
	drawShadow(cell, pos.x, pos.y);
	App.game.draw_class = 1;
}

void __stdcall drawSolidRectExHooked(int left, int top, int right, int bottom, uint32_t color, int draw_mode)
{
	auto offset = modules::MotionPrediction::Instance().drawSolidRect(left, top, right, bottom);
	if (!modules::HDText::Instance().drawSolidRect(left - offset.x, top - offset.y, right - offset.x, bottom - offset.y, color, draw_mode))
		drawSolidRectEx(left - offset.x, top - offset.y, right - offset.x, bottom - offset.y, color, draw_mode);

	modules::HDText::drawItemQuantity(false, left, bottom);
}

void __stdcall drawLineHooked(int x_start, int y_start, int x_end, int y_end, uint8_t color, uint8_t alpha)
{
	const auto offset = modules::MotionPrediction::Instance().drawLine(x_start, y_start);
	drawLine(x_start - offset.x, y_start - offset.y, x_end - offset.x, y_end - offset.y, color, alpha);
}

bool __stdcall drawGroundTileHooked(TileContext* tile, GFXLight* light, int x, int y, int world_x, int world_y, uint8_t alpha, int screen_panels, bool tile_data)
{
	// Drawing invisible tile crashes on glide mode.
	if (ISGLIDE3X() && tile) {
		const auto len = strlen(tile->szTileName);
		if (len > 8) {
			const auto name = tile->szTileName + len - 8;
			if (_stricmp(name, "Warp.dt1") == 0)
				return true;
		}
	}

	const auto offset = modules::MotionPrediction::Instance().getGlobalOffset();
	App.game.draw_class = tile && tile->dwOrientation == 15 ? 7 : 2; // DT1 orientation 15: roof (a floor up high)
	App.game.roof_height = tile ? (int)tile->wRoofIndex : 0;         // DT1 header: roof height
	App.game.tile_animated = tile && tile->bAnimated;                  // DT1 header: animated (water, lava)
	const bool ret = drawGroundTile(tile, light, x - offset.x, y - offset.y, world_x, world_y, alpha, screen_panels, tile_data);
	App.game.draw_class = 1;
	App.game.tile_animated = false;
	return ret;
}

// The tile's origin is the bottom-left of its image (blocks of 32 px). Recover it in vertex space from the drawn
// box (snapping the box-to-origin distance to whole blocks cancels camera smoothing offsets) and hand the
// footprint to the shadow pass: left walls rise from the origin to the right, right walls fall to it (slope 1/2).
static void addWallFootprint(TileContext* tile, int x, int y)
{
	const auto box = App.game.wall_box;
	if (box.x > 1e8f)
		return; // nothing drawn (off screen)
	const glm::vec2 origin = {
		box.x - std::round((box.x - x) / 32.0f) * 32.0f,
		box.w - std::round((box.w - y) / 32.0f) * 32.0f,
	};
	App.context->addWallSegment((int)tile->dwOrientation, origin, (float)tile->dwSizeX);
}

bool __stdcall drawWallTileHooked(TileContext* tile, int x, int y, GFXLight* light, int screen_panels)
{
	const auto offset = modules::MotionPrediction::Instance().getGlobalOffset(true);
	App.game.draw_class = 3;
	App.game.wall_orientation = tile->dwOrientation;
	App.game.wall_box = { 1e9f, 1e9f, -1e9f, -1e9f };
	const bool ret = drawWallTile(tile, x - offset.x, y - offset.y, light, screen_panels);
	addWallFootprint(tile, x - offset.x, y - offset.y);
	App.game.wall_orientation = 0;
	App.game.draw_class = 1;
	return ret;
}

bool __stdcall drawTransWallTileHooked(TileContext* tile, int x, int y, GFXLight* light, int screen_panels, uint8_t alpha)
{
	const auto offset = modules::MotionPrediction::Instance().getGlobalOffset(true);
	App.game.draw_class = 3;
	App.game.wall_orientation = tile->dwOrientation;
	App.game.wall_box = { 1e9f, 1e9f, -1e9f, -1e9f };
	// Perspective: D2 fades every wall in front of the player; in 3D that reads as the floor drawn over the wall. Draw it
	// solid and let the game shader open a see-through hole only where it covers the player.
	App.game.faded_wall = App.persp.active && ISGLIDE3X();
	const bool ret = App.game.faded_wall ? drawWallTile(tile, x - offset.x, y - offset.y, light, screen_panels) : drawTransWallTile(tile, x - offset.x, y - offset.y, light, screen_panels, alpha);
	App.game.faded_wall = false;
	addWallFootprint(tile, x - offset.x, y - offset.y);
	App.game.wall_orientation = 0;
	App.game.draw_class = 1;
	return ret;
}

bool __stdcall drawShadowTileHooked(TileContext* tile, int x, int y, int draw_mode, int screen_panels)
{
	if (hideD2Shadows()) // baked shadow tiles: trees, buildings
		return true;
	const auto offset = modules::MotionPrediction::Instance().getGlobalOffset(true);
	App.game.draw_class = 4;
	const bool ret = drawShadowTile(tile, x - offset.x, y - offset.y, draw_mode, screen_panels);
	App.game.draw_class = 1;
	return ret;
}

void __fastcall takeScreenShotHooked()
{
	App.context->getCommandBuffer()->pushCommand(CommandType::TakeScreenShot);
}

void __fastcall drawNormalTextHooked(const wchar_t* str, int x, int y, uint32_t color, uint32_t centered)
{
	// Glide mode light gray text appears black. So direct to dark gray.
	if (ISGLIDE3X() && !App.hd_text.active && color == 15)
		color = 5;

	// uint32_t len = getNormalTextWidth(str);
	// drawLine(x, y, x + len, y, 100, 255);
	// drawLine(x, y - 15, x + len, y - 15, 100, 255);
	// drawLine(x, y - 15, x, y, 100, 255);
	// drawLine(x + len, y - 15, x + len, y, 100, 255);

	const auto pos = modules::MotionPrediction::Instance().drawText(str, x, y, D2DrawFn::NormalText);
	if (!modules::HDText::Instance().drawText(str, pos.x, pos.y, color, centered))
		drawNormalText(str, pos.x, pos.y, color, centered);
}

void __fastcall drawNormalTextExHooked(const wchar_t* str, int x, int y, uint32_t color, uint32_t centered, uint32_t trans_lvl)
{
	const auto pos = modules::MotionPrediction::Instance().drawText(str, x, y, D2DrawFn::NormalTextEx);
	if (!modules::HDText::Instance().drawText(str, pos.x, pos.y, color, centered, trans_lvl))
		drawNormalTextEx(str, pos.x, pos.y, color, centered, trans_lvl);
}

void __fastcall drawFramedTextHooked(const wchar_t* str, int x, int y, uint32_t color, uint32_t centered)
{
	const auto pos = modules::MotionPrediction::Instance().drawText(str, x, y, D2DrawFn::FramedText);
	if (!modules::HDText::Instance().drawFramedText(str, pos.x, pos.y, color, centered))
		drawFramedText(str, pos.x, pos.y, color, centered);
}

void __fastcall drawRectangledTextHooked(const wchar_t* str, int x, int y, uint32_t rect_color, uint32_t rect_transparency, uint32_t color)
{
	glm::ivec2 pos = { x, y };
	// transparency 2 = stats-panel popup (screen-fixed). 1 and 5 = ground item labels.
	if (rect_transparency != 2)
		pos = modules::MotionPrediction::Instance().drawText(str, x, y, D2DrawFn::RectangledText);
	if (!modules::HDText::Instance().drawRectangledText(str, pos.x, pos.y, rect_transparency, color))
		drawRectangledText(str, pos.x, pos.y, rect_color, rect_transparency, color);
}

uint32_t __fastcall getNormalTextWidthHooked(const wchar_t* str)
{
	if (modules::HDText::Instance().isActive())
		return modules::HDText::Instance().getNormalTextWidth(str, 0);
	return getNormalTextWidth(str);
}

uint32_t __fastcall getNormalTextNWidthHooked(const wchar_t* str, const int n_chars)
{
	// trace_log("%ws	%i", str, n_chars);
	if (wcscmp(str, L"") == 0 || App.game.screen == GameScreen::Menu && n_chars <= 3)
		return getNormalTextNWidth(str, n_chars);

	if (modules::HDText::Instance().isActive())
		return modules::HDText::Instance().getNormalTextWidth(str, n_chars);
	return getNormalTextNWidth(str, n_chars);
}

uint32_t __fastcall getFramedTextSizeHooked(const wchar_t* str, uint32_t* width, uint32_t* height)
{
	if (modules::HDText::Instance().isActive())
		return modules::HDText::Instance().getFramedTextSize(str, width, height);
	return getFramedTextSize(str, width, height);
}

uint16_t __fastcall getFontHeightHooked()
{
	if (modules::HDText::Instance().isActive())
		return modules::HDText::Instance().getFontHeight();
	return getFontHeight();
}

uint32_t __fastcall setTextSizeHooked(uint32_t size)
{
	modules::HDText::Instance().setTextSize(size);
	size = (size > 13) ? 11 : size;
	return setTextSize(size);
}

void rectangledTextBegin()
{
	modules::MotionPrediction::Instance().textMotion(D2DrawFn::NormalText);
	modules::HDText::Instance().borderedRect(true);
}

void rectangledTextEnd()
{
	modules::MotionPrediction::Instance().textMotion(D2DrawFn::None);
	modules::HDText::Instance().borderedRect(false);
}

void unitHoverText()
{
	modules::MotionPrediction::Instance().unitHoverTextMotion();
}

void altItemsText()
{
	modules::MotionPrediction::Instance().altItemsTextMotion();
}

void drawRectFrame()
{
	modules::HDText::Instance().drawRectFrame();
}

void drawUnitHealthBar()
{
	modules::HDText::Instance().drawUnitHealthBar();
}

void loadUIImage()
{
	modules::HDText::Instance().loadUIImage();
}

void drawSubTextA()
{
	modules::HDText::Instance().drawSubText(1);
}

void drawSubTextB()
{
	modules::HDText::Instance().drawSubText(2);
}

void drawSubTextC()
{
	modules::HDText::Instance().drawSubText(3);
}

void levelEntryText()
{
	modules::HDText::Instance().startEntryText();
}

// mxl
void __fastcall AutomapStartHooked()
{
	automapDrawBegin();
	return AutomapStart();
}

void __fastcall AutomapEndHooked()
{
	automapDrawEnd();
	return AutomapEnd();
}

}