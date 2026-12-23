#include "psp/cell_renderer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <sys/stat.h>
#include <new>
#include <utility>

#include "mwrender/animation.hpp"
#include "mwrender/npcanimation.hpp"
#include "mwrender/objectpaging.hpp"
#include "mwrender/objects.hpp"
#include "mwworld/player.hpp"
#include "mwworld/worldimp.hpp"
#include "mwbase/session.hpp"
#include "mwsound/soundmanagerimp.hpp"
#include "mwbase/sessionhelpers.hpp"
#include "mwmechanics/npcstats.hpp"
#include "mwmechanics/enchantinghelpers.hpp"
#include "mwmechanics/alchemyhelpers.hpp"
#include "mwdialogue/dialoguemanagerimp.hpp"
#include "mwgui/savegamedialog.hpp"
#include "mwgui/windowmanagerimp.hpp"
#include "components/debug/log.hpp"
#include "components/esm3/loadregn.hpp"
#include "components/debug/profile.hpp"
#include "psp/input_game.h"
#include "psp/gu_list.h"
#include "psp/log.h"
extern "C" { extern unsigned long long g_pspDrawListFlushes; }

#include "psp/render_profile.hpp"
#include "platform/linear.hpp"
#include "platform/cache.hpp"
#include "platform/cellarena.hpp"
#include "platform/console.hpp"
#include "platform/render_types.hpp"
#include "platform/asset_manifest.hpp"
#include "platform/audio_psp.hpp"

#include "platform/psp_memory.h"
#include "platform/ptx1_format.hpp"
#include <malloc.h>
#include <pspgu.h>
#include <pspctrl.h>
#include <pspkernel.h>

std::string attrName(const World& world, int index);
// (mwphysics/playerphysics.cpp: what last pushed the player's body back)
extern const char* g_playerBlock;
std::string skillName(const World& world, int index);
std::string specName(const World& world, int index);

namespace
{
Session s_session;
PspGameplayInputState s_inputState{};
RenderCamera s_camera{};
bool s_loaded;
bool s_quickKeyOverview = false;
#if defined(MWPSP_AUTOINPUT)
bool s_forcePlay;
int s_forceHudTarget = -1;
std::vector<std::string> s_forceDoors;
size_t s_forceDoorIndex;
int s_forceMapNoteDelay;
#endif
bool s_runtimeInitialized;
int s_menuFocus;
uint32_t s_audioReportAt;
int s_menuMode;
int s_optionsTab;
int s_optionsFocus;
int s_arrestFocus;
int s_deathFocus;
bool s_deathScreenActive;
int s_statsPage;
int s_statsSkillFocus;
bool s_statsSkillTooltip;
int s_magicFocus;
bool s_magicTooltip;
float s_mapCenterX, s_mapCenterY, s_mapExtent, s_mapHomeExtent;
bool s_mapGlobal;
bool s_worldMapTried;
PlatformTexture s_worldMapTexture{};
std::vector<PlatformTexture> s_worldMapDetailTextures;
std::vector<unsigned char> s_worldMapDetailState;
int s_restFocus;
int s_saveFocus;
bool s_menuNotice;
std::string s_ownedSavePath;
std::string s_dataRoot;
std::string s_startCell;
std::string s_nameBuffer;
// (the last frame's controls, for the profile state line: what the pad's steps became)
float s_dbgMoveX, s_dbgMoveY, s_dbgLookX, s_dbgLookY;
int s_nameCursor;
int s_chargenFocus;
// (the game's own message boxes: a script's tutorial text, with its buttons)
int s_messageFocus;
int s_messageScroll;
int s_chargenScreen = -1;
int s_raceMode;
int s_classField;
int s_classPicking = -1;
int s_classOption;
int s_classKeyboardCursor;
int s_classTextTarget = -1;
std::string s_classTextBuffer;
int s_dialogueFocus;
int s_dialogueRevision = -1;
int s_dialogueScroll;
// (openmw_dialogue_window.layout: the history page shows this many lines at the PSP's 0.62 book-text scale)
constexpr int kPspDialogueTextRows = 16;
bool pspInteriorMapBounds(const Cell& cell, float minXY[2], float& size);
std::vector<std::string> pspBookLines(const std::string& text, int maxChars);
std::vector<std::string> pspMagicChoices(Session& session);
int s_travelFocus;
int s_travelScroll;
int s_trainingFocus;
int s_repairFocus;
int s_rechargeFocus;
int s_enchantFocus;
int s_enchantCatalogFocus;
int s_enchantEffectFocus;
int s_enchantEditField;
int s_enchantPickerFocus;
int s_spellShopFocus;
int s_barterFocus;
int s_barterScroll;
int s_persuadeFocus;
int s_inventoryFocus;
int s_alchemyFocus;
int s_alchemyPane;
int s_containerFocus;
int s_containerScroll;
int s_containerRef = -1;
int s_journalFocus;
int s_journalScroll;
int s_journalCurrent = -1;
int s_journalTab;
int s_journalCategory;
int s_journalLinkFocus;
int s_journalListScroll;
bool s_journalTopicOpen;
std::string s_journalEntriesCacheKey;
std::vector<int> s_journalEntriesCache;
std::vector<int> s_journalCategoryCountsCache;
int s_journalLinkCacheEntry = -1;
size_t s_journalLinkCacheTopicCount;
std::vector<std::string> s_journalLinksCache;
std::string s_bookText;
std::string s_bookKey;
std::vector<std::string> s_bookPages;
std::vector<std::string> s_scrollLines;   // scrolls: all wrapped lines (including [[img:...]]), scrolled continuously
int s_bookPressedButton = -1;      // 0 prev, 1 next, 2 take, 3 close (one frame while the button is pressed)
std::string s_journalText;
std::string s_journalTitle;
std::vector<std::string> s_journalLines;
std::vector<SaveInfo> s_saveChoices;

// M4-UI: the original title/game menu. s_bootMenu stays true until a session starts; s_titleScreen selects the
// title main menu or one of its sub-screens. The original button art is converted from the player's own data and
// loaded only while a menu is up.
enum PspTitleScreen { PSP_TITLE_MAIN, PSP_TITLE_LOAD, PSP_TITLE_OPTIONS, PSP_TITLE_CREDITS, PSP_TITLE_CONFIRM };
UiThemeDef s_uiTheme;
PlatformTexture s_menuTexture{};
bool s_menuTextureTried;
bool s_menuTextureOk;
PlatformTexture s_menuOverTexture{};
bool s_menuOverTried;
bool s_menuOverOk;
std::string s_menuOverName;
PlatformTexture s_fontTexture{};
PlatformTexture s_atlasTexture{};
bool s_fontTextureTried;
bool s_fontTextureOk;
bool s_atlasTextureTried;
bool s_atlasTextureOk;
PlatformTexture s_titleLogo{};
bool s_titleLogoTried;
bool s_titleLogoOk;
PlatformTexture s_hudTarget{}, s_hudBarRed{}, s_hudBarBlue{}, s_hudBarGreen{};
PlatformTexture s_hudBarTop{}, s_hudBarBottom{}, s_hudBarVert{};
PlatformTexture s_hudHealth{}, s_hudMagicka{}, s_hudFatigue{}, s_hudSneak{}, s_hudHand{};
PlatformTexture s_hudWerewolfOverlay{}, s_hudWerewolfHand{};
bool s_hudWerewolfOverlayTried, s_hudWerewolfOverlayOk;
bool s_hudWerewolfHandTried, s_hudWerewolfHandOk;
// The original icons\k attribute and skill pictures, for the stats and class screens (8 + 27).
PlatformTexture s_statIcons[35]{};
bool s_statIconTried[35]{}, s_statIconOk[35]{};
// The selected birthsign's constellation, loaded for the birthsign screen (one at a time).
PlatformTexture s_chargenArt{};
std::string s_chargenArtId;
bool s_chargenArtOk;
// The selected class's level-up picture (textures/levelup/<class>.dds), shown beside the class list.
PlatformTexture s_classArt{};
std::string s_classArtId;
bool s_classArtOk;
// The reading screen's own picture: the open book or the scroll (one at a time).
PlatformTexture s_bookArtTexture{};
std::string s_bookArtKey;
ArtRef s_bookArtRef{};
bool s_bookArtOk;
// The original reading-screen buttons (idle/over/pressed art from art/book/), loaded only while reading.
struct PspBookButtonArt { const char* key; PlatformTexture texture; bool tried = false, ok = false; };
PspBookButtonArt s_bookButtonArt[] = {
	{ "take_idle", {}, false, false }, { "take_over", {}, false, false }, { "take_pressed", {}, false, false },
	{ "close_idle", {}, false, false }, { "close_over", {}, false, false }, { "close_pressed", {}, false, false },
	{ "prev_idle", {}, false, false }, { "prev_over", {}, false, false }, { "prev_pressed", {}, false, false },
	{ "next_idle", {}, false, false }, { "next_over", {}, false, false }, { "next_pressed", {}, false, false },
};
// The book pictures on a spread (a few slots; the same picture can appear on both pages and every frame).
struct PspBookPictureSlot { std::string key; PlatformTexture texture; ArtRef ref; bool ok = false; unsigned lastUsed = 0; };
constexpr int kBookPictureSlots = 4;
PspBookPictureSlot s_bookPictures[kBookPictureSlots];
unsigned s_bookPictureClock;
// Century Gothic, the original book/journal page font, loaded only while reading.
PlatformTexture s_bookFontTexture{};
const UiFontDef* s_bookFontDef = nullptr;
bool s_bookFontTried, s_bookFontOk;
PlatformTexture s_bookFontBigTexture{};
const UiFontDef* s_bookFontBigDef = nullptr;
bool s_bookFontBigTried, s_bookFontBigOk;
PlatformTexture s_daedricFontTexture{};
const UiFontDef* s_daedricFontDef = nullptr;
bool s_daedricFontTried, s_daedricFontOk;
PlatformTexture s_hudCompass{};
bool s_hudCompassTried, s_hudCompassOk;
bool s_hudHealthTried, s_hudHealthOk;
bool s_hudMagickaTried, s_hudMagickaOk;
bool s_hudFatigueTried, s_hudFatigueOk;
bool s_hudSneakTried, s_hudSneakOk;
bool s_hudHandTried, s_hudHandOk;
bool s_hudTargetTried, s_hudTargetOk;
bool s_hudBarRedTried, s_hudBarRedOk;
bool s_hudBarBlueTried, s_hudBarBlueOk;
bool s_hudBarGreenTried, s_hudBarGreenOk;
bool s_hudBarTopTried, s_hudBarTopOk;
bool s_hudBarBottomTried, s_hudBarBottomOk;
bool s_hudBarVertTried, s_hudBarVertOk;
bool s_bootMenu;
bool s_titleQuit;
int s_titleScreen = PSP_TITLE_MAIN;
int s_titleFocus;
int s_titleNotice;
int s_confirmAction = -1;    // the pending New/Exit action, -1 none
int s_confirmFocus;          // 0 No, 1 Yes
int s_creditsScroll;

struct UiVertex
{
	unsigned int color;
	float x, y, z;
};

void uiRect(float x, float y, float w, float h, unsigned int color)
{
	pspReserveDrawList(sizeof(UiVertex) * 6 + 64);
	UiVertex* v = static_cast<UiVertex*>(sceGuGetMemory(sizeof(UiVertex) * 6));
	const UiVertex points[6] = {
		{ color, x, y, 0.0f }, { color, x + w, y, 0.0f }, { color, x, y + h, 0.0f },
		{ color, x + w, y, 0.0f }, { color, x + w, y + h, 0.0f }, { color, x, y + h, 0.0f }
	};
	std::copy(points, points + 6, v);
	sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 6, nullptr, v);
}

// Focused list/row selection: the port's dark gold fill with a thin bevel (bright top/left, dark bottom/right)
// so selected service/journal/options rows match the original button bevels without a 9-slice frame on short rows.
void pspFocusRect(float x, float y, float w, float h)
{
	if (w <= 0.0f || h <= 0.0f)
		return;
	uiRect(x, y, w, h, GU_RGBA(77, 59, 34, 255));
	if (h >= 3.0f)
	{
		uiRect(x, y, w, 1.0f, GU_RGBA(185, 143, 78, 255));
		uiRect(x, y + h - 1.0f, w, 1.0f, GU_RGBA(45, 35, 24, 255));
	}
	if (w >= 3.0f)
	{
		uiRect(x, y, 1.0f, h, GU_RGBA(239, 211, 157, 160));
		uiRect(x + w - 1.0f, y, 1.0f, h, GU_RGBA(45, 35, 24, 255));
	}
}

const unsigned char* uiGlyph(char c)
{
	static const unsigned char glyphs[26][5] = {
		{ 0x7e,0x11,0x11,0x11,0x7e }, { 0x7f,0x49,0x49,0x49,0x36 }, { 0x3e,0x41,0x41,0x41,0x22 },
		{ 0x7f,0x41,0x41,0x22,0x1c }, { 0x7f,0x49,0x49,0x49,0x41 }, { 0x7f,0x09,0x09,0x09,0x01 },
		{ 0x3e,0x41,0x49,0x49,0x7a }, { 0x7f,0x08,0x08,0x08,0x7f }, { 0x00,0x41,0x7f,0x41,0x00 },
		{ 0x20,0x40,0x41,0x3f,0x01 }, { 0x7f,0x08,0x14,0x22,0x41 }, { 0x7f,0x40,0x40,0x40,0x40 },
		{ 0x7f,0x02,0x0c,0x02,0x7f }, { 0x7f,0x04,0x08,0x10,0x7f }, { 0x3e,0x41,0x41,0x41,0x3e },
		{ 0x7f,0x09,0x09,0x09,0x06 }, { 0x3e,0x41,0x51,0x21,0x5e }, { 0x7f,0x09,0x19,0x29,0x46 },
		{ 0x46,0x49,0x49,0x49,0x31 }, { 0x01,0x01,0x7f,0x01,0x01 }, { 0x3f,0x40,0x40,0x40,0x3f },
		{ 0x1f,0x20,0x40,0x20,0x1f }, { 0x7f,0x20,0x18,0x20,0x7f }, { 0x63,0x14,0x08,0x14,0x63 },
		{ 0x07,0x08,0x70,0x08,0x07 }, { 0x61,0x51,0x49,0x45,0x43 }
	};
	static const unsigned char digits[10][5] = {
		{ 0x3e,0x45,0x49,0x51,0x3e }, { 0x00,0x42,0x7f,0x40,0x00 }, { 0x62,0x51,0x49,0x49,0x46 },
		{ 0x22,0x41,0x49,0x49,0x36 }, { 0x18,0x14,0x12,0x7f,0x10 }, { 0x2f,0x49,0x49,0x49,0x31 },
		{ 0x3e,0x49,0x49,0x49,0x32 }, { 0x01,0x71,0x09,0x05,0x03 }, { 0x36,0x49,0x49,0x49,0x36 },
		{ 0x26,0x49,0x49,0x49,0x3e }
	};
	// (the marks the game's own text uses: the labels above cut theirs, and a name like Morrowind's "Dagoth Ur's
	// 'Sunder'" or a line's punctuation must not run its words together. A column is 5 cells wide, a row a bit, top
	// first, as the letters above)
	static const unsigned char punctuation[][5] = {
		{ 0x00,0x00,0x40,0x00,0x00 },   // .
		{ 0x00,0x00,0x60,0x00,0x00 },   // ,
		{ 0x00,0x00,0x24,0x00,0x00 },   // :
		{ 0x00,0x50,0x24,0x00,0x00 },   // ;
		{ 0x03,0x00,0x00,0x00,0x00 },   // '
		{ 0x03,0x00,0x03,0x00,0x00 },   // "
		{ 0x40,0x30,0x08,0x06,0x01 },   // /
		{ 0x08,0x08,0x3e,0x08,0x08 },   // +
		{ 0x08,0x08,0x08,0x08,0x08 },   // -
		{ 0x00,0x00,0x5f,0x00,0x00 },   // !
		{ 0x02,0x01,0x51,0x09,0x06 },   // ?
		{ 0x00,0x1c,0x22,0x41,0x00 },   // (
		{ 0x00,0x41,0x22,0x1c,0x00 },   // )
		{ 0x23,0x13,0x08,0x64,0x62 },   // %
		{ 0x14,0x08,0x3e,0x08,0x14 },   // *
		{ 0x08,0x14,0x22,0x41,0x00 },   // <
		{ 0x00,0x41,0x22,0x14,0x08 },   // >
		{ 0x41,0x41,0x41,0x41,0x41 },   // _
	};
	static const char punctuationKeys[] = ".,:;'\"/+-!?()%*<>_";
	if (c >= 'a' && c <= 'z')
		c = static_cast<char>(c - 'a' + 'A');
	if (c >= 'A' && c <= 'Z')
		return glyphs[c - 'A'];
	if (c >= '0' && c <= '9')
		return digits[c - '0'];
	for (int i = 0; punctuationKeys[i]; ++i)
		if (punctuationKeys[i] == c)
			return punctuation[i];
	return nullptr;
}

bool pspThemeText(const char* text, float x, float y, unsigned int color);
bool pspThemeTextScaled(const char* text, float x, float y, float scale, unsigned int color);
float pspUiTextWidth(const char* text);

void uiTextProceduralScaled(const char* text, float x, float y, float scale, unsigned int color)
{
	if (scale <= 0.0f)
		return;
	int chars = 0, count = 0;
	for (int i = 0; text[i]; ++i)
	{
		const unsigned char* glyph = uiGlyph(text[i]);
		if (!glyph)
			continue;
		chars = i + 1;
		for (int col = 0; col < 5; ++col)
			for (int row = 0; row < 7; ++row)
				if (glyph[col] & (1u << row))
					count += 2;
	}
	if (!count)
		return;
	pspReserveDrawList(count * sizeof(UiVertex) + 64);
	UiVertex* v = static_cast<UiVertex*>(sceGuGetMemory(count * sizeof(UiVertex)));
	int at = 0;
	for (int i = 0; i < chars; ++i)
	{
		const unsigned char* glyph = uiGlyph(text[i]);
		if (!glyph)
			continue;
		for (int col = 0; col < 5; ++col)
			for (int row = 0; row < 7; ++row)
				if (glyph[col] & (1u << row))
				{
					const float px = x + i * 12.0f * scale + col * 2.0f * scale;
					const float py = y + row * 2.0f * scale;
					v[at++] = { color, px, py, 0.0f };
					v[at++] = { color, px + 2.0f * scale, py + 2.0f * scale, 0.0f };
				}
	}
	sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, count, nullptr, v);
}

void uiTextProcedural(const char* text, float x, float y, unsigned int color)
{
	int chars = 0, count = 0;
	for (int i = 0; text[i]; ++i)
	{
		const unsigned char* glyph = uiGlyph(text[i]);
		if (!glyph)
			continue;
		chars = i + 1;
		for (int col = 0; col < 5; ++col)
			for (int row = 0; row < 7; ++row)
				if (glyph[col] & (1u << row))
					count += 2;
	}
	if (!count)
		return;
	pspReserveDrawList(count * sizeof(UiVertex) + 64);
	UiVertex* v = static_cast<UiVertex*>(sceGuGetMemory(count * sizeof(UiVertex)));
	int at = 0;
	for (int i = 0; i < chars; ++i)
	{
		const unsigned char* glyph = uiGlyph(text[i]);
		if (!glyph)
			continue;
		for (int col = 0; col < 5; ++col)
			for (int row = 0; row < 7; ++row)
				if (glyph[col] & (1u << row))
				{
					v[at++] = { color, x + i * 12.0f + col * 2.0f, y + row * 2.0f, 0.0f };
					v[at++] = { color, x + i * 12.0f + col * 2.0f + 2.0f, y + row * 2.0f + 2.0f, 0.0f };
				}
	}
	sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, count, nullptr, v);
}

void uiTriangle(float x0, float y0, float x1, float y1, float x2, float y2, unsigned int color)
{
	pspReserveDrawList(sizeof(UiVertex) * 3 + 64);
	UiVertex* v = static_cast<UiVertex*>(sceGuGetMemory(sizeof(UiVertex) * 3));
	v[0] = { color, x0, y0, 0.0f };
	v[1] = { color, x1, y1, 0.0f };
	v[2] = { color, x2, y2, 0.0f };
	sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 3, nullptr, v);
}

void uiTextRaw(const char* text, float x, float y, unsigned int color)
{
	if (pspThemeText(text, x, y, color))
		return;
	uiTextProcedural(text, x, y, color);
}

// The HUD's small print: the same original font at a fraction of its menu size, so names fit their place.
void uiTextScaled(const char* text, float x, float y, float scale, unsigned int color)
{
	if (pspThemeTextScaled(text, x, y, scale, color))
		return;
	uiTextProceduralScaled(text, x, y, scale, color);
}

float pspUiTextWidthScaled(const char* text, float scale)
{
	return pspUiTextWidth(text) * scale;
}

// The PSP's face buttons and shoulders, as small badges in place of the words in hints. A token parser is used rather
// than rewriting every screen's string. Normal prose is left alone: `uiText` only promotes all-uppercase button words,
// and `uiHintScaled` is the explicit mixed-case entry point for the smaller hint lines.
enum UiButton { UI_CROSS, UI_CIRCLE, UI_SQUARE, UI_TRIANGLE, UI_L, UI_R, UI_DPAD, UI_START, UI_SELECT,
	UI_UP, UI_DOWN, UI_LEFT, UI_RIGHT, UI_NUB };

int uiButtonToken(const char* token, int length)
{
	static const struct { const char* name; int button; } words[] = {
		{ "CROSS", UI_CROSS }, { "CIRCLE", UI_CIRCLE }, { "SQUARE", UI_SQUARE }, { "TRIANGLE", UI_TRIANGLE },
		{ "TRI", UI_TRIANGLE }, { "START", UI_START }, { "SELECT", UI_SELECT }, { "DPAD", UI_DPAD },
		{ "L", UI_L }, { "R", UI_R }, { "UP", UI_UP }, { "DOWN", UI_DOWN }, { "LEFT", UI_LEFT }, { "RIGHT", UI_RIGHT },
		{ "NUB", UI_NUB }, { "ANALOG", UI_NUB },
	};
	for (const auto& word : words)
		if (static_cast<int>(std::strlen(word.name)) == length)
		{
			bool same = true;
			for (int i = 0; i < length; ++i)
				same = same && std::toupper(static_cast<unsigned char>(token[i]))
					== static_cast<unsigned char>(word.name[i]);
			if (same)
				return word.button;
		}
	return -1;
}

// Draw one badge and return its width. `scale` lets the smaller hint lines use proportionate badges; START/SELECT are
// wider pills labelled STA/SEL so they cannot be mistaken for a keyboard "S".
float uiButtonBadge(int button, float x, float y, float scale)
{
	if (!(scale > 0.0f))
		scale = 1.0f;
	const bool wide = button == UI_START || button == UI_SELECT || button == UI_NUB;
	const float baseWidth = button == UI_NUB ? 30.0f : wide ? 34.0f : 16.0f;
	const float w = baseWidth * scale, h = 16.0f * scale;
	const float top = y + 1.0f * scale;
	unsigned bg = GU_RGBA(70, 62, 52, 235);
	switch (button)
	{
	case UI_CROSS: bg = GU_RGBA(170, 62, 52, 235); break;
	case UI_CIRCLE: bg = GU_RGBA(178, 142, 48, 235); break;
	case UI_SQUARE: bg = GU_RGBA(150, 82, 145, 235); break;
	case UI_TRIANGLE: bg = GU_RGBA(60, 132, 82, 235); break;
	case UI_L: case UI_R: bg = GU_RGBA(74, 96, 130, 235); break;
	case UI_NUB: bg = GU_RGBA(56, 72, 82, 235); break;
	default: break;
	}
	uiRect(x, top, w, h, bg);
	const unsigned fg = GU_RGBA(255, 248, 232, 255);
	const float cx = x + w * 0.5f, cy = top + h * 0.5f;
	auto letter = [&](const char* text)
	{
		const float tw = pspUiTextWidthScaled(text, scale);
		uiTextScaled(text, x + (w - tw) * 0.5f, y, scale, fg);
	};
	const float k = scale;
	auto bar = [&](float rx, float ry, float rw, float rh) { uiRect(cx + rx * k, cy + ry * k, rw * k, rh * k, fg); };
	switch (button)
	{
	case UI_CROSS: letter("X"); break;
	case UI_CIRCLE: letter("O"); break;
	case UI_L: letter("L"); break;
	case UI_R: letter("R"); break;
	case UI_START:
	{
		const float tw = pspUiTextWidthScaled("STA", k);
		uiTextScaled("STA", x + (w - tw) * 0.5f, y, k, fg);
		break;
	}
	case UI_SELECT:
	{
		const float tw = pspUiTextWidthScaled("SEL", k);
		uiTextScaled("SEL", x + (w - tw) * 0.5f, y, k, fg);
		break;
	}
	case UI_NUB:
	{
		const float tw = pspUiTextWidthScaled("NUB", k * 0.85f);
		uiTextScaled("NUB", x + (w - tw) * 0.5f, y, k * 0.85f, fg);
		break;
	}
	case UI_SQUARE:
		bar(-5, -5, 10, 1); bar(-5, 4, 10, 1); bar(-5, -5, 1, 10); bar(4, -5, 1, 10);
		break;
	case UI_TRIANGLE:
		uiTriangle(cx - 5.0f * k, cy + 4.0f * k, cx + 5.0f * k, cy + 4.0f * k, cx, cy - 5.0f * k, fg);
		break;
	case UI_DPAD:
		bar(-5, -1.5f, 10, 3); bar(-1.5f, -5, 3, 10);
		break;
	case UI_LEFT:
		uiTriangle(cx + 5.0f * k, cy - 5.0f * k, cx + 5.0f * k, cy + 5.0f * k, cx - 4.0f * k, cy, fg);
		break;
	case UI_RIGHT:
		uiTriangle(cx - 5.0f * k, cy - 5.0f * k, cx - 5.0f * k, cy + 5.0f * k, cx + 4.0f * k, cy, fg);
		break;
	case UI_UP:
		uiTriangle(cx - 5.0f * k, cy + 4.0f * k, cx + 5.0f * k, cy + 4.0f * k, cx, cy - 5.0f * k, fg);
		break;
	case UI_DOWN:
		uiTriangle(cx - 5.0f * k, cy - 4.0f * k, cx + 5.0f * k, cy - 4.0f * k, cx, cy + 5.0f * k, fg);
		break;
	default: break;
	}
	return w;
}

bool uiTextWithButtons(const char* text, float x, float y, unsigned color, float scale, bool requireUpper)
{
	if (!text)
		return false;
	if (!(scale > 0.0f))
		scale = 1.0f;
	auto tokenButton = [&](const char* start, const char* end) {
		if (requireUpper)
			for (const char* q = start; q < end; ++q)
				if (std::islower(static_cast<unsigned char>(*q)))
					return -1;
		return uiButtonToken(start, static_cast<int>(end - start));
	};
	bool has = false;
	for (const char* p = text; *p;)
	{
		while (*p && !std::isalnum(static_cast<unsigned char>(*p))) ++p;
		const char* start = p;
		while (*p && std::isalnum(static_cast<unsigned char>(*p))) ++p;
		if (p > start && tokenButton(start, p) >= 0)
		{
			has = true;
			break;
		}
	}
	if (!has)
		return false;
#if defined(MWPSP_PROFILE)
	static bool loggedBadges;
	if (!loggedBadges)
	{
		logf("ui: button-word hints use PSP badges (X/O/square/triangle/L/R/d-pad)");
		loggedBadges = true;
	}
#endif
	float at = x;
	const char* p = text;
	auto drawToken = [&](const char* start, const char* end) {
		const std::string token(start, end);
		if (scale == 1.0f)
		{
			uiTextRaw(token.c_str(), at, y, color);
			at += pspUiTextWidth(token.c_str());
		}
		else
		{
			uiTextScaled(token.c_str(), at, y, scale, color);
			at += pspUiTextWidthScaled(token.c_str(), scale);
		}
	};
	while (*p)
	{
		if (std::isalnum(static_cast<unsigned char>(*p)))
		{
			const char* start = p;
			while (*p && std::isalnum(static_cast<unsigned char>(*p))) ++p;
			const int button = tokenButton(start, p);
			if (button >= 0)
			{
				const float w = uiButtonBadge(button, at, y, scale);
				at += w + 2.0f * scale;
			}
			else
				drawToken(start, p);
		}
		else
		{
			const char* start = p;
			while (*p && !std::isalnum(static_cast<unsigned char>(*p))) ++p;
			// one normal space between hints; the portable strings use runs of spaces, which need not be preserved
			if (p > start)
			{
				const char sep = *start;
				if (sep == ' ')
					at += 6.0f * scale;
				else
					for (const char* q = start; q < p; ++q)
					{
						const char one[2] = { *q, 0 };
						if (scale == 1.0f)
						{
							uiTextRaw(one, at, y, color);
							at += pspUiTextWidth(one);
						}
						else
						{
							uiTextScaled(one, at, y, scale, color);
							at += pspUiTextWidthScaled(one, scale);
						}
					}
			}
		}
	}
	return true;
}

void uiText(const char* text, float x, float y, unsigned int color)
{
	if (uiTextWithButtons(text, x, y, color, 1.0f, true))
		return;
	uiTextRaw(text, x, y, color);
}

// Smaller hint lines (options footer, race/class/dialogue/book hints): badges scaled to the text, mixed case allowed.
void uiHintScaled(const char* text, float x, float y, float scale, unsigned int color)
{
	if (uiTextWithButtons(text, x, y, color, scale, false))
		return;
	uiTextScaled(text, x, y, scale, color);
}

// M4-UI: the original menu button art. The converter packs the player's own textures/menu_*.dds into one PTX1
// atlas; the runtime loads it only while a menu is up and gives the bytes back when play resumes.
struct UiTexVertex
{
	float u, v;
	unsigned int color;
	float x, y, z;
};

const UiPiece* pspMenuPiece(const char* name)
{
	if (!s_menuTextureOk || !name)
		return nullptr;
	auto it = s_uiTheme.menuPieces.find(name);
	return it == s_uiTheme.menuPieces.end() ? nullptr : &it->second;
}

bool pspMenuShareSaves()
{
	s_saveChoices = savesList(s_dataRoot.c_str());
	return !s_saveChoices.empty();
}

bool pspSavingAllowed()
{
	auto it = s_session.w.globals.find("chargenstate");
	return !s_loaded || (it != s_session.w.globals.end() && it->second == -1.0f);
}

bool pspEnsureUiTheme();

bool pspLoadMenuTexture()
{
	if (s_menuTextureTried)
		return s_menuTextureOk;
	s_menuTextureTried = true;
	if (s_dataRoot.empty())
		return false;
	// (use the already parsed theme by reference: copying the map/string theme here at 0 free linear bytes crashed)
	if (!pspEnsureUiTheme())
	{
		logf("ui: no UI theme in %s; the original menu uses text buttons", s_dataRoot.c_str());
		return false;
	}
	const UiThemeDef& theme = s_uiTheme;
	if (theme.menuFile.empty())
	{
		logf("ui: no menu button atlas in %s; the original menu uses text buttons", s_dataRoot.c_str());
		return false;
	}
	const std::string path = s_dataRoot + "/" + theme.menuFile;
	s_menuTextureOk = texImportFile(&s_menuTexture, path.c_str());
	if (!s_menuTextureOk)
		logf("ui: could not load the menu button atlas %s; text buttons instead", path.c_str());
	else
		logf("ui: original menu buttons %dx%d from %s (%d pieces), GE %ux%u fmt %u stride %u data %p",
			theme.menuW, theme.menuH, theme.menuFile.c_str(), (int)theme.menuPieces.size(),
			(unsigned)s_menuTexture.width, (unsigned)s_menuTexture.height, (unsigned)s_menuTexture.format,
			(unsigned)s_menuTexture.stride, s_menuTexture.data);
	return s_menuTextureOk;
}

void pspFreeMenuOver();

void pspFreeMenuTexture()
{
	if (s_menuTextureOk || s_menuTexture.data)
		deferredTexDelete(&s_menuTexture);
	s_menuTextureOk = false;
	s_menuTextureTried = false;
	pspFreeMenuOver();
}

bool pspLoadMenuOver(const char* name)
{
	if (!name)
		return false;
	if (s_menuOverTried && s_menuOverName == name)
		return s_menuOverOk;
	if (s_menuOverOk || s_menuOverTexture.data)
		deferredTexDelete(&s_menuOverTexture);
	s_menuOverOk = false;
	s_menuOverTried = true;
	s_menuOverName = name;
	const std::string key = std::string(name) + "_over";
	if (!pspEnsureUiTheme())
		return false;
	auto it = s_uiTheme.textures.find(key);
	if (it == s_uiTheme.textures.end() || it->second.file.empty())
		return false;
	const std::string path = s_dataRoot + "/" + it->second.file;
	s_menuOverOk = texImportFile(&s_menuOverTexture, path.c_str());
	return s_menuOverOk;
}

void pspFreeMenuOver()
{
	if (s_menuOverOk || s_menuOverTexture.data)
		deferredTexDelete(&s_menuOverTexture);
	s_menuOverOk = false;
	s_menuOverTried = false;
	s_menuOverName.clear();
}

bool hasUiTheme(const UiThemeDef& theme)
{
	return !theme.fontFile.empty() || !theme.atlasFile.empty() || !theme.menuFile.empty();
}

bool pspEnsureUiTheme()
{
	if (hasUiTheme(s_uiTheme))
		return true;
	if (s_loaded)
	{
		// Direct start. The PSP UI is the sole consumer and outlives the session.
		if (!hasUiTheme(s_session.w.game.ui))
			return false;
		s_uiTheme = std::move(s_session.w.game.ui);
		return true;
	}
	const std::string gameJson = s_dataRoot + "/game.json";
	return gameLoadUiTheme(gameJson.c_str(), s_uiTheme) && hasUiTheme(s_uiTheme);
}

void pspBindUiTexture(const PlatformTexture& texture)
{
	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 0);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
	sceGuTexMode(texture.format, 0, 0, texture.swizzled ? GU_TRUE : GU_FALSE);
	if (texture.format == GU_PSM_T8 && texture.palette)
	{
		sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
		sceGuClutLoad(32, texture.palette);
	}
	sceGuTexImage(0, texture.width, texture.height, texture.stride, texture.data);
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
	sceGuTexFilter(GU_LINEAR, GU_LINEAR);
	sceGuTexWrap(GU_CLAMP, GU_CLAMP);
}

// (GU_TRANSFORM_2D samples texture coordinates in texels, as PSPSDK's own sprite samples do)
void pspDrawUiPiece(const PlatformTexture& texture, const UiPiece& piece, float x, float y, float w, float h,
	unsigned int tint)
{
	if (!texture.data || !piece.w || !piece.h || w <= 0.0f || h <= 0.0f)
		return;
	const float u0 = (float)piece.x;
	const float v0 = (float)piece.y;
	const float u1 = (float)(piece.x + piece.w);
	const float v1 = (float)(piece.y + piece.h);
	pspBindUiTexture(texture);
	pspReserveDrawList(sizeof(UiTexVertex) * 6 + 64);
	UiTexVertex* v = static_cast<UiTexVertex*>(sceGuGetMemory(sizeof(UiTexVertex) * 6));
	const UiTexVertex points[6] = {
		{ u0, v0, tint, x, y, 0.0f }, { u1, v0, tint, x + w, y, 0.0f }, { u0, v1, tint, x, y + h, 0.0f },
		{ u1, v0, tint, x + w, y, 0.0f }, { u1, v1, tint, x + w, y + h, 0.0f }, { u0, v1, tint, x, y + h, 0.0f }
	};
	std::copy(points, points + 6, v);
	sceGuDrawArray(GU_TRIANGLES,
		GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 6, nullptr, v);
	sceGuDisable(GU_TEXTURE_2D);
}

// The saved 32x32 interior fog grid as one 32x32 RGBA4444 texture (2 KiB in static storage). The GE's bilinear filter
// interpolates OpenMW's per-square fog levels (0 seen .. 15 never seen) into a smooth gradient, instead of the 32x32
// stair steps the per-square rectangles drew. Rebuilt only when the cell's grid changes; the GE reads it every frame.
alignas(16) unsigned short s_fogTexels[World::kMapFog * World::kMapFog];
PlatformTexture s_fogTexture{};
std::string s_fogKey;
std::uint64_t s_fogHash;
bool s_fogReady;

const PlatformTexture* pspFogTexture(const std::vector<u8>& grid, const std::string& key)
{
	if (grid.size() != static_cast<size_t>(World::kMapFog * World::kMapFog))
		return nullptr;
	std::uint64_t hash = 1469598103934665603ull;
	for (u8 level : grid)
	{
		hash ^= level;
		hash *= 1099511628211ull;
	}
	if (!s_fogReady || s_fogKey != key || s_fogHash != hash)
	{
		for (int k = 0; k < World::kMapFog * World::kMapFog; ++k)
		{
			const unsigned int alpha = std::min(255u, static_cast<unsigned int>(grid[k]) * 17u);
			s_fogTexels[k] = static_cast<unsigned short>(alpha << 12);   // ABGR4444: black, alpha in the top nibble
		}
		sceKernelDcacheWritebackRange(s_fogTexels, sizeof(s_fogTexels));
		s_fogTexture = PlatformTexture{};
		s_fogTexture.data = s_fogTexels;
		s_fogTexture.width = World::kMapFog;
		s_fogTexture.height = World::kMapFog;
		s_fogTexture.stride = World::kMapFog;
		s_fogTexture.format = GU_PSM_4444;
		s_fogTexture.ownsData = false;
		s_fogKey = key;
		s_fogHash = hash;
		s_fogReady = true;
	}
	return &s_fogTexture;
}

// One bilinear fog quad over the grid's screen rectangle, clipped to the minimap's inner box or the whole screen.
void pspDrawFogRect(const PlatformTexture& texture, float x0, float y0, float x1, float y1, int clipX, int clipY,
	int clipW, int clipH)
{
	if (x1 <= x0 || y1 <= y0 || !std::isfinite(x0) || !std::isfinite(y0) || !std::isfinite(x1)
		|| !std::isfinite(y1))
		return;
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuScissor(clipX, clipY, clipW, clipH);
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	const UiPiece full = { 0, 0, static_cast<unsigned short>(World::kMapFog),
		static_cast<unsigned short>(World::kMapFog) };
	pspDrawUiPiece(texture, full, x0, y0, x1 - x0, y1 - y0, 0xFFFFFFFFu);
	sceGuDisable(GU_BLEND);
	sceGuScissor(0, 0, 480, 272);
}

bool pspLoadNamedUiTexture(const char* key, PlatformTexture& texture, bool& tried, bool& ok);

// A Tribunal custom map note (World::mapNotes): the original's marker picture when converted, else the small red
// square fallback (a dark rim and a red fill).
void pspDrawMapNoteMarker(float x, float y, float size)
{
	static PlatformTexture marker{};
	static bool tried = false, ok = false;
	if (pspLoadNamedUiTexture("menu_map_smark", marker, tried, ok) && marker.data)
	{
		const float half = size * 0.5f;
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		UiPiece full = { 0, 0, marker.width, marker.height };
		pspDrawUiPiece(marker, full, x - half, y - half, size, size, 0xFFFFFFFFu);
		sceGuDisable(GU_BLEND);
#if defined(MWPSP_PROFILE)
		static bool loggedMarker;
		if (!loggedMarker)
		{
			logf("map: original note marker menu_map_smark %dx%d", marker.width, marker.height);
			loggedMarker = true;
		}
#endif
		return;
	}
	const float half = size * 0.5f;
	uiRect(x - half, y - half, size, size, GU_RGBA(38, 12, 8, 240));
	uiRect(x - half + 1.0f, y - half + 1.0f, size - 2.0f, size - 2.0f, GU_RGBA(214, 58, 38, 255));
}

struct PspDetectView
{
	const char* where;
	float originX, originY;
	float centerX, centerY;
	float scaleX, scaleY;
	float clipX, clipY, clipW, clipH;
};

// Detect Animal / Enchantment / Key (effects 64, 65, 66): nearby matching refs show the original 8x8 map marker
// pictures (menu_map_dcreature / menu_map_dmagic / menu_map_dkey), or the 3DS coloured dots if art is absent.
void pspDrawDetectedMarkers(World& world, const PspDetectView& view)
{
	const float animal = world.effectTotal(64) * 22.0f;
	const float magic = world.effectTotal(65) * 22.0f;
	const float keys = world.effectTotal(66) * 22.0f;
	if (animal <= 0.0f && magic <= 0.0f && keys <= 0.0f)
		return;
	static const char* const markerKeys[3] = { "menu_map_dcreature", "menu_map_dmagic", "menu_map_dkey" };
	static PlatformTexture markerTex[3];
	static bool markerTried[3] = {}, markerOk[3] = {};
	static const unsigned int fallbackColour[3] = {
		static_cast<unsigned int>(GU_RGBA(230, 120, 60, 255)),
		static_cast<unsigned int>(GU_RGBA(120, 150, 255, 255)),
		static_cast<unsigned int>(GU_RGBA(250, 230, 90, 255))
	};
	auto isKey = [](const std::string& id) {
		return id.compare(0, 4, "key_") == 0 || id.find("_key") != std::string::npos;
	};
	auto enchanted = [&](const std::string& id) {
		const Object* object = world.game.object(id);
		return object && !object->ench.empty();
	};
	int counts[3] = {};
	world.forLoadedRefs([&](int i) {
		const Ref& r = world.refs[i];
		if (!r.visible() || r.pickedUp)
			return;
		const float dx = r.pos[0] - world.player.feet[0];
		const float dy = r.pos[1] - world.player.feet[1];
		const float distance = std::sqrt(dx * dx + dy * dy);
		int kind = -1;
		if (animal > 0.0f && distance < animal && r.actor >= 0 && !r.dead
			&& world.game.actors[r.actor].creature)
			kind = 0;
		bool holdsMagic = r.obj && !r.obj->ench.empty();
		bool holdsKey = isKey(r.idLower);
		for (const auto& content : r.contents)
		{
			holdsMagic |= enchanted(content.second);
			holdsKey |= isKey(content.second);
		}
		if (kind < 0 && magic > 0.0f && distance < magic && holdsMagic)
			kind = 1;
		if (kind < 0 && keys > 0.0f && distance < keys && holdsKey)
			kind = 2;
		if (kind < 0)
			return;
		const float sx = view.centerX + (r.pos[0] - view.originX) * view.scaleX;
		const float sy = view.centerY - (r.pos[1] - view.originY) * view.scaleY;
		if (sx < view.clipX || sx > view.clipX + view.clipW || sy < view.clipY
			|| sy > view.clipY + view.clipH)
			return;
		++counts[kind];
		if (pspLoadNamedUiTexture(markerKeys[kind], markerTex[kind], markerTried[kind], markerOk[kind])
			&& markerTex[kind].data)
		{
			sceGuEnable(GU_BLEND);
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
			UiPiece full = { 0, 0, markerTex[kind].width, markerTex[kind].height };
			pspDrawUiPiece(markerTex[kind], full, sx - 4.0f, sy - 4.0f, 8.0f, 8.0f, 0xFFFFFFFFu);
			sceGuDisable(GU_BLEND);
		}
		else
		{
			uiRect(sx - 2.0f, sy - 2.0f, 4.0f, 4.0f, GU_RGBA(0, 0, 0, 200));
			uiRect(sx - 1.0f, sy - 1.0f, 2.0f, 2.0f, fallbackColour[kind]);
		}
	});
#if defined(MWPSP_PROFILE)
	static int lastCounts[3][3] = { { -1, -1, -1 }, { -1, -1, -1 }, { -1, -1, -1 } };
	const int location = std::strcmp(view.where, "hud minimap") == 0 ? 0
		: std::strcmp(view.where, "world map") == 0 ? 1 : 2;
	const int total = counts[0] + counts[1] + counts[2];
	if (total && (counts[0] != lastCounts[location][0] || counts[1] != lastCounts[location][1]
		|| counts[2] != lastCounts[location][2]))
	{
		logf("map: detected markers %d (%s: creature %d, magic %d, key %d)", total,
			view.where, counts[0], counts[1], counts[2]);
		for (int k = 0; k < 3; ++k)
			lastCounts[location][k] = counts[k];
	}
#endif
}

// Item icons: the original 32 px pictures packed 8 x 8 in 256 px pages. Each icon needed by the HUD or an item list is
// extracted from its PTX page into a 32x32 RGBA4444 tile (2 KB) and kept in a small LRU cache (48 tiles = 96 KB).
// Keeping whole 256x256 RGBA4444 pages (128 KB each) thrashed: a 3-slot page cache reloaded four pages every frame
// for an inventory spanning pages 1, 2, 3 and 8 (4 fps in the game menu on hardware).
struct PspIconTileSlot
{
	int icon = -1;
	PlatformTexture texture{};
	bool ok = false;
	unsigned used = 0;
};
static constexpr int kPspIconTileSlots = 48;
PspIconTileSlot s_iconTileSlots[kPspIconTileSlots];
unsigned s_iconTileTick;

void pspFreeIconPages()
{
	for (PspIconTileSlot& slot : s_iconTileSlots)
	{
		if (slot.texture.data || slot.ok)
			deferredTexDelete(&slot.texture);
		slot = PspIconTileSlot{};
	}
}

bool pspLoadIconTile(int icon, PspIconTileSlot& slot, int page, int k)
{
	if (!pspEnsureUiTheme() || page < 0 || page >= static_cast<int>(s_uiTheme.iconPages.size()))
		return false;
	const std::string path = s_dataRoot + "/" + s_uiTheme.iconPages[page].first;
	FILE* f = std::fopen(path.c_str(), "rb");
	if (!f)
		return false;
	unsigned char headerBytes[ptx1::kHeaderBytes];
	ptx1::Header header;
	bool ok = false;
	if (std::fread(headerBytes, 1, sizeof(headerBytes), f) == sizeof(headerBytes)
		&& ptx1::decodeHeader(headerBytes, sizeof(headerBytes), header)
		&& (header.format == ptx1::kRgba4444 || header.format == ptx1::kRgb565))
	{
		const int perRow = s_uiTheme.iconPage / std::max(1, s_uiTheme.iconSize);
		const int tx = (k % perRow) * s_uiTheme.iconSize;
		const int ty = (k / perRow) * s_uiTheme.iconSize;
		const int tile = s_uiTheme.iconSize;
		if (perRow > 0 && tile > 0 && tx + tile <= static_cast<int>(header.width)
			&& ty + tile <= static_cast<int>(header.height))
		{
			// One contiguous read of the tile's rows (16 KB for 32 rows of a 256-pixel RGBA4444 page).
			const size_t rowBytes = static_cast<size_t>(header.stride) * 2;
			const size_t span = rowBytes * static_cast<size_t>(tile);
			std::vector<unsigned char> rows(span);
			if (std::fseek(f, static_cast<long>(ptx1::kHeaderBytes) + static_cast<long>(ty) * static_cast<long>(rowBytes),
					SEEK_SET) == 0 && std::fread(rows.data(), 1, span, f) == span)
			{
				const size_t tileBytes = static_cast<size_t>(tile) * static_cast<size_t>(tile) * 2;
				void* pixels = lockedLinearAlloc(tileBytes);
				if (pixels)
				{
					unsigned char* out = static_cast<unsigned char*>(pixels);
					for (int y = 0; y < tile; ++y)
						std::memcpy(out + static_cast<size_t>(y) * tile * 2,
							rows.data() + static_cast<size_t>(y) * rowBytes + static_cast<size_t>(tx) * 2,
							static_cast<size_t>(tile) * 2);
					platformWritebackDataCache(pixels, tileBytes);
					slot.texture = PlatformTexture{};
					slot.texture.data = pixels;
					slot.texture.width = static_cast<u16>(tile);
					slot.texture.height = static_cast<u16>(tile);
					slot.texture.stride = static_cast<u16>(tile);
					slot.texture.format = header.format == ptx1::kRgb565 ? GU_PSM_5650 : GU_PSM_4444;
					slot.texture.ownsData = true;
					slot.texture.swizzled = false;
					slot.icon = icon;
					slot.ok = true;
					ok = true;
				}
			}
		}
	}
	std::fclose(f);
	return ok;
}

const PlatformTexture* pspIconTexture(int icon)
{
	if (!pspEnsureUiTheme() || s_uiTheme.iconSize <= 0 || s_uiTheme.iconPage <= 0)
		return nullptr;
	for (PspIconTileSlot& slot : s_iconTileSlots)
		if (slot.icon == icon && slot.ok)
		{
			slot.used = ++s_iconTileTick;
			return &slot.texture;
		}
	const int perRow = s_uiTheme.iconPage / s_uiTheme.iconSize;
	const int perPage = perRow * perRow;
	if (perRow <= 0 || perPage <= 0)
		return nullptr;
	int pick = 0;
	for (int i = 0; i < kPspIconTileSlots; ++i)
	{
		if (!s_iconTileSlots[i].ok) { pick = i; break; }
		if (s_iconTileSlots[i].used < s_iconTileSlots[pick].used) pick = i;
	}
	PspIconTileSlot& slot = s_iconTileSlots[pick];
	if (slot.texture.data || slot.ok)
		deferredTexDelete(&slot.texture);
	slot = PspIconTileSlot{};
	if (!pspLoadIconTile(icon, slot, icon / perPage, icon % perPage))
		return nullptr;
	slot.used = ++s_iconTileTick;
	return &slot.texture;
}

bool pspDrawItemIcon(int icon, float x, float y, float size)
{
	if (icon < 0 || size <= 0.0f)
		return false;
	const PlatformTexture* texture = pspIconTexture(icon);
	if (!texture)
		return false;
	const UiPiece piece = { 0, 0, texture->width, texture->height };
	pspDrawUiPiece(*texture, piece, x, y, size, size, 0xFFFFFFFFu);
	return true;
}

void pspMenuTextureQuad(const UiPiece& piece, float x, float y, float w, float h, unsigned int tint)
{
	if (!s_menuTextureOk)
		return;
	pspDrawUiPiece(s_menuTexture, piece, x, y, w, h, tint);
}

bool pspLoadUiFont()
{
	if (s_fontTextureTried)
		return s_fontTextureOk;
	s_fontTextureTried = true;
	if (!pspEnsureUiTheme() || s_uiTheme.fontFile.empty())
		return false;
	const std::string path = s_dataRoot + "/" + s_uiTheme.fontFile;
	s_fontTextureOk = texImportFile(&s_fontTexture, path.c_str());
	if (!s_fontTextureOk)
		logf("ui: could not load the Magic Cards font %s; system font instead", path.c_str());
	return s_fontTextureOk;
}

bool pspLoadUiAtlas()
{
	if (s_atlasTextureTried)
		return s_atlasTextureOk;
	s_atlasTextureTried = true;
	if (!pspEnsureUiTheme() || s_uiTheme.atlasFile.empty())
		return false;
	const std::string path = s_dataRoot + "/" + s_uiTheme.atlasFile;
	s_atlasTextureOk = texImportFile(&s_atlasTexture, path.c_str());
	if (!s_atlasTextureOk)
		logf("ui: could not load the window frame atlas %s; plain panels instead", path.c_str());
	return s_atlasTextureOk;
}

void pspFreeUiFont()
{
	if (s_fontTextureOk || s_fontTexture.data)
		deferredTexDelete(&s_fontTexture);
	s_fontTextureOk = false;
	s_fontTextureTried = false;
}

void pspFreeUiAtlas()
{
	if (s_atlasTextureOk || s_atlasTexture.data)
		deferredTexDelete(&s_atlasTexture);
	s_atlasTextureOk = false;
	s_atlasTextureTried = false;
}

bool pspLoadTitleLogo()
{
	if (s_titleLogoTried)
		return s_titleLogoOk;
	s_titleLogoTried = true;
	const std::string path = s_dataRoot + "/art/menu_morrowind.ptx";
	s_titleLogoOk = texImportFile(&s_titleLogo, path.c_str());
	if (!s_titleLogoOk)
		logf("ui: title logo unavailable at %s; using a plain title", path.c_str());
	return s_titleLogoOk;
}

void pspFreeTitleLogo()
{
	if (s_titleLogoOk || s_titleLogo.data)
		deferredTexDelete(&s_titleLogo);
	s_titleLogoOk = false;
	s_titleLogoTried = false;
}

bool pspLoadNamedUiTexture(const char* key, PlatformTexture& texture, bool& tried, bool& ok)
{
	if (tried)
		return ok;
	tried = true;
	if (!pspEnsureUiTheme())
		return false;
	auto it = s_uiTheme.textures.find(key);
	if (it == s_uiTheme.textures.end() || it->second.file.empty())
		return false;
	const std::string path = s_dataRoot + "/" + it->second.file;
	ok = texImportFile(&texture, path.c_str());
	return ok;
}

// The 32 px icons\k pictures (health, magicka, fatigue, sneak) are individual files, not the menu texture map.
bool pspLoadKeyIcon(const char* key, PlatformTexture& texture, bool& tried, bool& ok)
{
	if (tried)
		return ok;
	tried = true;
	if (!pspEnsureUiTheme())
		return false;
	auto it = s_uiTheme.keyIcons.find(key);
	if (it == s_uiTheme.keyIcons.end() || it->second.file.empty())
		return false;
	const std::string path = s_dataRoot + "/" + it->second.file;
	ok = texImportFile(&texture, path.c_str());
	return ok;
}

// HUD art entries in game.art.hud (werewolf_overlay / werewolf_hand when a Bloodmoon package provides them).
bool pspLoadHudArt(World& world, const char* key, PlatformTexture& texture, bool& tried, bool& ok)
{
	if (tried)
		return ok;
	tried = true;
	auto it = world.game.art.hud.find(key);
	if (it == world.game.art.hud.end() || it->second.file.empty())
	{
		logf("hud: %s art unavailable", key);
		return false;
	}
	const std::string path = s_dataRoot + "/" + it->second.file;
	ok = texImportFile(&texture, path.c_str());
#if defined(MWPSP_PROFILE)
	if (ok)
		logf("hud: %s %dx%d loaded", key, it->second.w, it->second.h);
	else
		logf("hud: %s art unavailable (load failed)", key);
#endif
	return ok;
}

void pspFreeBookArt()
{
	if (s_bookArtOk || s_bookArtTexture.data)
		deferredTexDelete(&s_bookArtTexture);
	s_bookArtOk = false;
	s_bookArtKey.clear();
	for (PspBookButtonArt& button : s_bookButtonArt)
	{
		if (button.ok || button.texture.data)
			deferredTexDelete(&button.texture);
		button.texture = PlatformTexture{};
		button.ok = false;
		button.tried = false;
	}
	for (PspBookPictureSlot& slot : s_bookPictures)
	{
		if (slot.ok || slot.texture.data)
			deferredTexDelete(&slot.texture);
		slot.key.clear();
		slot.texture = PlatformTexture{};
		slot.ref = ArtRef{};
		slot.ok = false;
		slot.lastUsed = 0;
	}
	s_bookPictureClock = 0;
	if (s_bookFontOk || s_bookFontTexture.data)
		deferredTexDelete(&s_bookFontTexture);
	s_bookFontOk = false;
	s_bookFontTried = false;
	s_bookFontDef = nullptr;
	if (s_bookFontBigOk || s_bookFontBigTexture.data)
		deferredTexDelete(&s_bookFontBigTexture);
	s_bookFontBigOk = false;
	s_bookFontBigTried = false;
	s_bookFontBigDef = nullptr;
	if (s_daedricFontOk || s_daedricFontTexture.data)
		deferredTexDelete(&s_daedricFontTexture);
	s_daedricFontOk = false;
	s_daedricFontTried = false;
	s_daedricFontDef = nullptr;
}

void pspFreeHudTextures()
{
	if (s_hudTargetOk || s_hudTarget.data) deferredTexDelete(&s_hudTarget);
	if (s_hudBarRedOk || s_hudBarRed.data) deferredTexDelete(&s_hudBarRed);
	if (s_hudBarBlueOk || s_hudBarBlue.data) deferredTexDelete(&s_hudBarBlue);
	if (s_hudBarGreenOk || s_hudBarGreen.data) deferredTexDelete(&s_hudBarGreen);
	if (s_hudBarTopOk || s_hudBarTop.data) deferredTexDelete(&s_hudBarTop);
	if (s_hudBarBottomOk || s_hudBarBottom.data) deferredTexDelete(&s_hudBarBottom);
	if (s_hudBarVertOk || s_hudBarVert.data) deferredTexDelete(&s_hudBarVert);
	if (s_hudHealthOk || s_hudHealth.data) deferredTexDelete(&s_hudHealth);
	if (s_hudMagickaOk || s_hudMagicka.data) deferredTexDelete(&s_hudMagicka);
	if (s_hudFatigueOk || s_hudFatigue.data) deferredTexDelete(&s_hudFatigue);
	if (s_hudSneakOk || s_hudSneak.data) deferredTexDelete(&s_hudSneak);
	if (s_hudHandOk || s_hudHand.data) deferredTexDelete(&s_hudHand);
	if (s_hudWerewolfOverlayOk || s_hudWerewolfOverlay.data) deferredTexDelete(&s_hudWerewolfOverlay);
	if (s_hudWerewolfHandOk || s_hudWerewolfHand.data) deferredTexDelete(&s_hudWerewolfHand);
	for (int i = 0; i < 35; ++i)
		if (s_statIconOk[i] || s_statIcons[i].data)
			deferredTexDelete(&s_statIcons[i]);
	std::fill(std::begin(s_statIconOk), std::end(s_statIconOk), false);
	std::fill(std::begin(s_statIconTried), std::end(s_statIconTried), false);
	if (s_chargenArtOk || s_chargenArt.data) deferredTexDelete(&s_chargenArt);
	s_chargenArtOk = false;
	s_chargenArtId.clear();
	if (s_classArtOk || s_classArt.data) deferredTexDelete(&s_classArt);
	s_classArtOk = false;
	s_classArtId.clear();
	pspFreeBookArt();
	if (s_hudCompassOk || s_hudCompass.data) deferredTexDelete(&s_hudCompass);
	s_hudTargetOk = s_hudBarRedOk = s_hudBarBlueOk = s_hudBarGreenOk = false;
	s_hudHealthOk = s_hudMagickaOk = s_hudFatigueOk = s_hudSneakOk = s_hudHandOk = s_hudCompassOk = false;
	s_hudBarTopOk = s_hudBarBottomOk = s_hudBarVertOk = false;
	s_hudTargetTried = s_hudBarRedTried = s_hudBarBlueTried = s_hudBarGreenTried = false;
	s_hudBarTopTried = s_hudBarBottomTried = s_hudBarVertTried = false;
	s_hudHealthTried = s_hudMagickaTried = s_hudFatigueTried = s_hudSneakTried = false;
	s_hudHandTried = false;
	s_hudWerewolfOverlayTried = s_hudWerewolfOverlayOk = false;
	s_hudWerewolfHandTried = s_hudWerewolfHandOk = false;
	s_hudCompassTried = false;
}

int pspUtf8Next(const unsigned char*& p)
{
	const unsigned char c = *p;
	if (c < 0x80)
	{
		++p;
		return c;
	}
	int extra = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
	if (extra < 0)
	{
		++p;
		return '?';
	}
	int cp = c & (0x3F >> extra);
	++p;
	for (int i = 0; i < extra; ++i)
	{
		if ((*p & 0xC0) != 0x80)
			return '?';
		cp = (cp << 6) | (*p & 0x3F);
		++p;
	}
	return cp;
}

const UiGlyph* pspGlyph(int cp)
{
	auto it = s_uiTheme.glyphs.find((u32)cp);
	if (it != s_uiTheme.glyphs.end())
		return &it->second;
	it = s_uiTheme.glyphs.find('?');
	return it != s_uiTheme.glyphs.end() ? &it->second : nullptr;
}

float pspThemeLineHeight()
{
	return s_uiTheme.fontLine > 0.0f ? s_uiTheme.fontLine : 16.0f;
}

float pspUiTextWidth(const char* text)
{
	if (!text)
		return 0.0f;
	if (!s_fontTextureOk || s_uiTheme.fontFile.empty() || s_uiTheme.glyphs.empty())
		return (float)std::strlen(text) * 12.0f;
	float w = 0.0f;
	const unsigned char* p = (const unsigned char*)text;
	while (*p)
	{
		const int cp = pspUtf8Next(p);
		if (const UiGlyph* g = pspGlyph(cp))
			w += g->advance + g->bearX;
	}
	return w;
}

bool pspThemeTextFont(const PlatformTexture& font, const std::unordered_map<u32, UiGlyph>& glyphs,
	const char* text, float x, float y, float scale, unsigned int color)
{
	if (!text || !font.data || glyphs.empty() || scale <= 0.0f)
		return false;
	struct Pending { const UiGlyph* g; float x; };
	static constexpr int kChunk = 128;       // 128 glyph quads fit a command list comfortably; longer strings split
	Pending pending[kChunk];
	bool bound = false;
	auto flush = [&](int count) {
		if (!count)
			return;
		if (!bound)
		{
			sceGuEnable(GU_BLEND);
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
			pspBindUiTexture(font);
			bound = true;
		}
		pspReserveDrawList(sizeof(UiTexVertex) * 6 * count + 64);
		UiTexVertex* v = static_cast<UiTexVertex*>(sceGuGetMemory(sizeof(UiTexVertex) * 6 * count));
		int at = 0;
		for (int i = 0; i < count; ++i)
		{
			const UiGlyph& g = *pending[i].g;
			const float gx = pending[i].x;
			const float gy = y + g.bearY * scale;
			const float gw = g.w * scale, gh = g.h * scale;
			const float u0 = (float)g.x, v0 = (float)g.y;
			const float u1 = (float)(g.x + g.w), v1 = (float)(g.y + g.h);
			const UiTexVertex points[6] = {
				{ u0, v0, color, gx, gy, 0.0f }, { u1, v0, color, gx + gw, gy, 0.0f },
				{ u0, v1, color, gx, gy + gh, 0.0f }, { u1, v0, color, gx + gw, gy, 0.0f },
				{ u1, v1, color, gx + gw, gy + gh, 0.0f }, { u0, v1, color, gx, gy + gh, 0.0f }
			};
			std::copy(points, points + 6, v + at);
			at += 6;
		}
		sceGuDrawArray(GU_TRIANGLES,
			GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, at, nullptr, v);
	};
	int n = 0;
	float pen = x;
	const unsigned char* p = (const unsigned char*)text;
	while (*p)
	{
		const int cp = pspUtf8Next(p);
		auto found = glyphs.find(static_cast<u32>(cp));
		if (found == glyphs.end())
			continue;
		const UiGlyph* g = &found->second;
		if (g->w > 0 && g->h > 0)
		{
			pending[n++] = { g, pen + g->bearX * scale };
			if (n == kChunk)
			{
				flush(n);
				n = 0;
			}
		}
		pen += (g->advance + g->bearX) * scale;
	}
	flush(n);
	if (!bound)
		return true;      // (spaces only: the original font handled the string)
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_BLEND);
	return true;
}

bool pspThemeTextScaled(const char* text, float x, float y, float scale, unsigned int color)
{
	return pspThemeTextFont(s_fontTexture, s_uiTheme.glyphs, text, x, y, scale, color);
}

bool pspThemeText(const char* text, float x, float y, unsigned int color)
{
	return pspThemeTextScaled(text, x, y, 1.0f, color);
}

void pspLoadBookFont();

// Journal and dialogue page text use the original Century Gothic face (the reading screens already do); fall back to
// Magic Cards when the converted font is absent. Loaded lazily and freed with the book art/shutdown.
void pspGothicTextScaled(const char* text, float x, float y, float scale, unsigned int color)
{
	pspLoadBookFont();
	if (s_bookFontOk && s_bookFontDef && !s_bookFontDef->glyphs.empty())
		pspThemeTextFont(s_bookFontTexture, s_bookFontDef->glyphs, text, x, y, scale, color);
	else
		uiTextScaled(text, x, y, scale, color);
}

// Century Gothic Big, for reading-screen headings (journal entry titles, dialogue speaker name), with Magic Cards
// fallback when the converted font is absent.
void pspGothicBigTextScaled(const char* text, float x, float y, float scale, unsigned int color)
{
	pspLoadBookFont();
	if (s_bookFontBigOk && s_bookFontBigDef && !s_bookFontBigDef->glyphs.empty())
		pspThemeTextFont(s_bookFontBigTexture, s_bookFontBigDef->glyphs, text, x, y, scale, color);
	else
		uiTextScaled(text, x, y, scale, color);
}

// The original Daedric face, for the otherwise-port-drawn Credits placeholder heading; falls back to Gothic Big /
// Magic Cards when the converted font is absent.
void pspDaedricTextScaled(const char* text, float x, float y, float scale, unsigned int color)
{
	pspLoadBookFont();
	if (s_daedricFontOk && s_daedricFontDef && !s_daedricFontDef->glyphs.empty())
		pspThemeTextFont(s_daedricFontTexture, s_daedricFontDef->glyphs, text, x, y, scale, color);
	else
		pspGothicBigTextScaled(text, x, y, scale, color);
}

// The original 9-slice window borders: menu_thin_border (MW_Box), menu_thick_border (MW_Dialog).
void pspFrame(const char* style, float x, float y, float w, float h)
{
	static const char* parts[8] = { "_top_left_corner", "_top", "_top_right_corner", "_left", "_right",
		"_bottom_left_corner", "_bottom", "_bottom_right_corner" };
	const UiPiece* p[8];
	bool all = s_atlasTextureOk && pspEnsureUiTheme();
	for (int i = 0; i < 8 && all; ++i)
	{
		auto it = s_uiTheme.pieces.find(std::string(style) + parts[i]);
		p[i] = it == s_uiTheme.pieces.end() ? nullptr : &it->second;
		all = p[i] != nullptr;
	}
	if (!all)
	{
		const unsigned int c = GU_RGBA(185, 143, 78, 255);
		uiRect(x, y, w, 1.0f, c);
		uiRect(x, y + h - 1.0f, w, 1.0f, c);
		uiRect(x, y + 1.0f, 1.0f, h - 2.0f, c);
		uiRect(x + w - 1.0f, y + 1.0f, 1.0f, h - 2.0f, c);
		return;
	}
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	const float l = p[0]->w, t = p[0]->h, r = p[2]->w, b = p[5]->h;
	pspDrawUiPiece(s_atlasTexture, *p[0], x, y, l, t, 0xFFFFFFFFu);
	pspDrawUiPiece(s_atlasTexture, *p[2], x + w - r, y, r, t, 0xFFFFFFFFu);
	pspDrawUiPiece(s_atlasTexture, *p[5], x, y + h - b, l, b, 0xFFFFFFFFu);
	pspDrawUiPiece(s_atlasTexture, *p[7], x + w - r, y + h - b, r, b, 0xFFFFFFFFu);
	pspDrawUiPiece(s_atlasTexture, *p[1], x + l, y, w - l - r, p[1]->h, 0xFFFFFFFFu);
	pspDrawUiPiece(s_atlasTexture, *p[6], x + l, y + h - p[6]->h, w - l - r, p[6]->h, 0xFFFFFFFFu);
	pspDrawUiPiece(s_atlasTexture, *p[3], x, y + t, p[3]->w, h - t - b, 0xFFFFFFFFu);
	pspDrawUiPiece(s_atlasTexture, *p[4], x + w - p[4]->w, y + t, p[4]->w, h - t - b, 0xFFFFFFFFu);
	sceGuDisable(GU_BLEND);
}

// A service/inventory/journal window: the dark panel inside the original menu_thick_border 9-slice frame.
void pspDialogPanel()
{
	uiRect(28.0f, 18.0f, 424.0f, 242.0f, GU_RGBA(26, 22, 18, 245));
	pspFrame("menu_thick_border", 28.0f, 18.0f, 424.0f, 242.0f);
}

// Original gold rule under a service screen's title/subtitle block.
void pspDialogRule(float y)
{
	uiRect(46.0f, y, 388.0f, 1.0f, GU_RGBA(185, 143, 78, 255));
}

// A converted UI atlas piece (e.g. Morrowind's equipped / magic item cell backgrounds). The item backgrounds keep
// the original 44x44 top-left crop of their 64x64 pictures, as the 3DS inventory grid does.
bool pspDrawAtlasPiece(const char* name, float x, float y, float w, float h, float crop = 0.0f)
{
	if (!s_atlasTextureOk || !name || !pspEnsureUiTheme())
		return false;
	auto it = s_uiTheme.pieces.find(name);
	if (it == s_uiTheme.pieces.end() || !it->second.w || !it->second.h)
		return false;
	UiPiece piece = it->second;
	if (crop > 0.0f)
	{
		if (piece.w > crop) piece.w = static_cast<unsigned short>(crop);
		if (piece.h > crop) piece.h = static_cast<unsigned short>(crop);
	}
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	pspDrawUiPiece(s_atlasTexture, piece, x, y, w, h, 0xFFFFFFFFu);
	sceGuDisable(GU_BLEND);
	return true;
}

// Keep the original font/frame textures only while a menu or message is up: the town cell needs the bytes back
// the moment play resumes.
void pspUiThemeTick()
{
	bool text, frame;
	if (!s_loaded)
	{
		text = true;      // the title text itself uses Magic Cards
		frame = s_titleScreen != PSP_TITLE_MAIN;
	}
	else
	{
		// The HUD's cell/weapon names, the minimap frame and the breath dialog need the font and 9-slice while playing.
		text = true;
		frame = true;
	}
	if (text)
		pspLoadUiFont();
	else
		pspFreeUiFont();
	if (frame)
		pspLoadUiAtlas();
	else
		pspFreeUiAtlas();
	// The HUD draws the equipped weapon's and active effects' item icons during play, and the inventory/container/barter
	// lists need their pages too: keep the small three-page cache while a game is loaded.
	if (!s_loaded)
		pspFreeIconPages();
}

// The original image buttons are 128x64 at 640x480; 96x48 keeps their proportions on the 480x272 screen. The
// label is baked into the art, so the fallback can only be the port's own font.
void pspMenuButton(const char* piece, const char* label, float x, float y, bool focused, bool enabled)
{
	// (OpenMW trims the 16 px transparent band from the bottom of each 128x64 image: 96x36 here, the 0.75 scale of
	// the original 128x48, so the buttons stack as they do on the 640x480 screen)
	const float w = 96.0f, h = 36.0f;
	// No panel behind the labels (they showed as black boxes over the logo): the original is gold text straight over
	// the picture. A black shadow copy under the text (tint 0x90000000 = black with 56% alpha; the old 0x00000090 was
	// transparent) keeps it readable on the bright logo.
	const UiPiece* art = pspMenuPiece(piece);
	const bool over = focused && enabled && pspLoadMenuOver(piece);
	if (over)
	{
		UiPiece full = { 0, 0, s_menuOverTexture.width, s_menuOverTexture.height };
		// (the over art is native 128x64: use the top 48 rows, as the normal atlas is trimmed)
		if (full.h > 48)
			full.h = 48;
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		pspDrawUiPiece(s_menuOverTexture, full, x + 2.0f, y + 2.0f, w, h, 0x90000000u);   // drop shadow
		pspDrawUiPiece(s_menuOverTexture, full, x, y, w, h, 0xFFFFFFFFu);
		sceGuDisable(GU_BLEND);
	}
	else if (art)
	{
		UiPiece trimmed = *art;
		if (trimmed.h > 36)
			trimmed.h = 36;
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		pspMenuTextureQuad(trimmed, x + 2.0f, y + 2.0f, w, h, 0x90000000u);   // drop shadow
		pspMenuTextureQuad(trimmed, x, y, w, h, enabled ? 0xFFFFFFFFu : 0xFF707070u);
		sceGuDisable(GU_BLEND);
	}
	else
	{
		uiRect(x, y, w, h, enabled ? GU_RGBA(48, 37, 25, 235) : GU_RGBA(34, 29, 23, 235));
		const float textY = y + (h - 14.0f) * 0.5f;
		uiText(label, x + (w - (float)std::strlen(label) * 12.0f) * 0.5f, textY,
			enabled ? GU_RGBA(223, 201, 159, 255) : GU_RGBA(120, 110, 95, 255));
	}
	if (focused && !over)
	{
		const unsigned int gold = GU_RGBA(223, 201, 159, 255);
		uiRect(x - 2.0f, y - 2.0f, w + 4.0f, 2.0f, gold);
		uiRect(x - 2.0f, y + h, w + 4.0f, 2.0f, gold);
		uiRect(x - 2.0f, y, 2.0f, h, gold);
		uiRect(x + w, y, 2.0f, h, gold);
	}
}

enum PspMenuAction { PSP_MENU_RETURN, PSP_MENU_NEW, PSP_MENU_SAVE, PSP_MENU_LOAD, PSP_MENU_OPTIONS, PSP_MENU_CREDITS,
	PSP_MENU_EXIT, PSP_MENU_ITEMS, PSP_MENU_MAGIC, PSP_MENU_JOURNAL, PSP_MENU_MAP, PSP_MENU_STATS, PSP_MENU_REST };
struct PspMenuItem { const char* piece; const char* label; int action; bool enabled; };

// True when the screens opened from the in-game menu come back to that menu when closed (the menu is their hub);
// a screen opened straight from play (Circle held for the inventory) closes back into play.
bool s_hubBack;

int pspMenuItems(bool inGame, PspMenuItem* out)
{
	int n = 0;
	auto add = [&](const char* piece, const char* label, int action, bool enabled = true) {
		out[n++] = { piece, label, action, enabled };
	};
	if (inGame)
	{
		// Left column: the screens the 3DS's touch HUD buttons open (mwgui/hud.cpp), with the same enabling rules.
		// The PSP has no touch screen, so the paused game menu is where they are reached.
		const World& w = s_session.w;
		add("menu_items", "Items", PSP_MENU_ITEMS, (w.menusEnabled & MENU_INVENTORY) != 0);
		add("menu_magic", "Magic", PSP_MENU_MAGIC, (w.menusEnabled & MENU_MAGIC) != 0 || !w.game.chargen);
		add("menu_journal", "Journal", PSP_MENU_JOURNAL, !w.journal.empty());
		add("menu_map", "Map", PSP_MENU_MAP, !w.game.map.file.empty()
			&& ((w.menusEnabled & MENU_MAP) != 0 || !w.game.chargen));
		add("menu_stats", "Stats", PSP_MENU_STATS, (w.menusEnabled & MENU_STATS) != 0);
		add("menu_rest", "Rest", PSP_MENU_REST, s_session.restEnabled());
		// Right column: the paused game menu itself
		add("menu_return", "Return", PSP_MENU_RETURN);
		add("menu_savegame", "Save", PSP_MENU_SAVE, pspSavingAllowed());
		add("menu_loadgame", "Load", PSP_MENU_LOAD, !s_saveChoices.empty());
		add("menu_options", "Options", PSP_MENU_OPTIONS);
		add("menu_newgame", "New", PSP_MENU_NEW);
		add("menu_exitgame", "Quit", PSP_MENU_EXIT);
		return n;
	}
	add("menu_newgame", "New", PSP_MENU_NEW);
	add("menu_loadgame", "Load", PSP_MENU_LOAD, !s_saveChoices.empty());
	add("menu_options", "Options", PSP_MENU_OPTIONS);
	add("menu_credits", "Credits", PSP_MENU_CREDITS);
	add("menu_exitgame", "Exit", PSP_MENU_EXIT);
	return n;
}

// A plain button for the in-game menu's screen entries (there is no original menu art for these: on the 3DS they
// are the bottom screen's text buttons). Dark panel, gold bevel, bright while focused.
void pspTextButton(const char* label, float x, float y, float w, float h, bool focused, bool enabled)
{
	uiRect(x, y, w, h, focused ? GU_RGBA(77, 59, 34, 245) : GU_RGBA(30, 24, 18, 235));
	const unsigned int border = focused ? GU_RGBA(239, 211, 157, 255) : GU_RGBA(120, 100, 68, 255);
	uiRect(x, y, w, 1.0f, border);
	uiRect(x, y + h - 1.0f, w, 1.0f, border);
	uiRect(x, y, 1.0f, h, border);
	uiRect(x + w - 1.0f, y, 1.0f, h, border);
	const float tw = pspUiTextWidth(label);
	uiText(label, x + (w - tw) * 0.5f, y + (h - 14.0f) * 0.5f,
		enabled ? (focused ? GU_RGBA(255, 242, 211, 255) : GU_RGBA(223, 201, 159, 255))
			: GU_RGBA(120, 110, 95, 255));
}

// In-game: two columns of six (screens on the left, the menu's own entries on the right). Titles: one column.
// Item order is column-major: 0..5 the left column, 6..11 the right.
void pspDrawMenuButtons(bool inGame)
{
	PspMenuItem items[16];
	const int n = pspMenuItems(inGame, items);
	if (!n)
		return;
	if (inGame)
	{
		const int rows = 6;
		const float top = 18.0f, pitch = 37.0f;
		const float leftX = 99.0f, leftW = 170.0f, leftH = 34.0f;
		const float rightX = 285.0f, rightH = 36.0f;
		if (s_titleFocus < 0 || s_titleFocus >= n)
			s_titleFocus = 0;
		for (int i = 0; i < n; ++i)
		{
			const int col = i / rows, row = i % rows;
			const float centerY = top + row * pitch + 18.0f;
			if (col == 0)
				pspTextButton(items[i].label, leftX, centerY - leftH * 0.5f, leftW, leftH, i == s_titleFocus,
					items[i].enabled);
			else
				pspMenuButton(items[i].piece, items[i].label, rightX, centerY - rightH * 0.5f, i == s_titleFocus,
					items[i].enabled);
		}
		uiText("CROSS CHOOSE", 128.0f, 248.0f, GU_RGBA(205, 184, 145, 255));
		uiText("CIRCLE RETURN", 290.0f, 248.0f, GU_RGBA(205, 184, 145, 255));
		return;
	}
	const float w = 96.0f, h = 36.0f, gap = 2.0f;
	const float total = n * h + (n - 1) * gap;
	// OpenMW: the title menu sits 24 px above the bottom (scaled)
	const float top = 272.0f - 18.0f - total;
	const float x = (480.0f - w) * 0.5f;
	if (s_titleFocus < 0 || s_titleFocus >= n)
		s_titleFocus = 0;
	for (int i = 0; i < n; ++i)
		pspMenuButton(items[i].piece, items[i].label, x, top + i * (h + gap), i == s_titleFocus, items[i].enabled);
}

void pspDrawTitleMenu()
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	// (the original title picture, cropped by the converter from the game's 1024x512 menu art)
	if (pspLoadTitleLogo())
	{
		// (the converter pads the 400x240 title picture to a 512x256 PTX1; draw only the picture)
		UiPiece all = { 0, 0, 400, 240 };
		pspDrawUiPiece(s_titleLogo, all, 0.0f, 0.0f, 480.0f, 272.0f, 0xFFFFFFFFu);

	}
	else
	{
		uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
		uiRect(0.0f, 0.0f, 480.0f, 3.0f, GU_RGBA(185, 143, 78, 255));
		uiText("MORROWIND", (480.0f - pspUiTextWidth("MORROWIND")) * 0.5f, 24.0f, GU_RGBA(223, 201, 159, 255));
		uiText("The Elder Scrolls III", (480.0f - pspUiTextWidth("The Elder Scrolls III")) * 0.5f, 46.0f,
			GU_RGBA(150, 128, 92, 255));
	}
	pspDrawMenuButtons(false);
	uiText("MWPSP", 476.0f - pspUiTextWidth("MWPSP"), 250.0f, GU_RGBA(120, 105, 80, 255));
	if (s_titleNotice == 1)
		uiText("Could not start the game", (480.0f - pspUiTextWidth("Could not start the game")) * 0.5f, 6.0f, GU_RGBA(232, 104, 84, 255));
	else if (s_titleNotice == 2)
		uiText("No saves to load", (480.0f - pspUiTextWidth("No saves to load")) * 0.5f, 6.0f, GU_RGBA(232, 104, 84, 255));
}

void pspSaveRow(const std::vector<SaveInfo>& saves, size_t i, std::string& left, std::string& right)
{
	const SaveInfo& s = saves[i];
	bool names = false;
	for (const SaveInfo& o : saves)
		names = names || (!o.name.empty() && !s.name.empty() && o.name != s.name);
	left = s.place.empty() ? s.title : names ? s.name + " - " + s.place : s.place;
	if (s.autosave)
		left = "Autosave: " + left;
	else if (s.bundled)
		left = "Starting point: " + left;
	right.clear();
	if (s.level > 0)
		right = "Lv " + std::to_string(s.level);
	if (s.time && !s.bundled)
	{
		const time_t t = static_cast<time_t>(s.time / 1000 - 2208988800ULL);
		const struct tm* tm = gmtime(&t);
		char buf[32] = {};
		if (tm)
			snprintf(buf, sizeof(buf), "%d/%d %02d:%02d", tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min);
		right += (right.empty() ? "" : "  ") + std::string(buf);
	}
}

std::string pspFitTextScaled(const std::string& text, float maxWidth, float scale)
{
	if (pspUiTextWidthScaled(text.c_str(), scale) <= maxWidth)
		return text;
	std::string out;
	const unsigned char* p = reinterpret_cast<const unsigned char*>(text.c_str());
	const unsigned char* end = p + text.size();
	while (p < end)
	{
		int len = 1;
		if ((*p & 0xE0) == 0xC0) len = 2;
		else if ((*p & 0xF0) == 0xE0) len = 3;
		else if ((*p & 0xF8) == 0xF0) len = 4;
		if (p + len > end) len = 1;
		std::string next = out + std::string(reinterpret_cast<const char*>(p), len);
		if (pspUiTextWidthScaled((next + "...").c_str(), scale) > maxWidth)
			break;
		out = next;
		p += len;
	}
	return out.empty() ? std::string() : out + "...";
}

// The Save/Load dialog: original thick frame, header band, two columns (save row/title on the left, level and date
// on the right from saveRow), a vertical scrollbar from the original theme pieces and button-badge hints. Used by the
// title Load screen and the in-game Load / death Choose Save screens (same list and selection).
void pspDrawSaveDialog(const char* heading)
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(12, 10, 8, 238));
	uiRect(34.0f, 14.0f, 412.0f, 244.0f, GU_RGBA(27, 22, 17, 252));
	pspFrame("menu_thick_border", 34.0f, 14.0f, 412.0f, 244.0f);
	uiRect(44.0f, 24.0f, 392.0f, 24.0f, GU_RGBA(48, 37, 25, 238));
	uiRect(44.0f, 49.0f, 392.0f, 1.0f, GU_RGBA(185, 143, 78, 255));
	uiTextScaled(heading, 54.0f, 28.0f, 0.78f, GU_RGBA(239, 211, 157, 255));
	uiTextScaled("SAVE / PLACE", 54.0f, 57.0f, 0.52f, GU_RGBA(150, 128, 92, 255));
	uiTextScaled("LEVEL / DATE", 324.0f, 57.0f, 0.52f, GU_RGBA(150, 128, 92, 255));
	const int count = static_cast<int>(s_saveChoices.size());
	static constexpr int kVisible = 5;
	const int first = count > kVisible ? std::max(0, std::min(s_saveFocus - kVisible / 2, count - kVisible)) : 0;
	if (count == 0)
	{
		const char* empty = "NO SAVES";
		uiTextScaled(empty, 240.0f - pspUiTextWidthScaled(empty, 0.72f) * 0.5f, 128.0f, 0.72f,
			GU_RGBA(205, 184, 145, 255));
	}
	else
	{
		for (int i = first; i < count && i < first + kVisible; ++i)
		{
			const float y = 76.0f + (i - first) * 25.0f;
			const bool selected = i == s_saveFocus;
			if (selected)
			{
				uiRect(46.0f, y - 3.0f, 380.0f, 22.0f, GU_RGBA(77, 59, 34, 245));
				uiRect(46.0f, y - 3.0f, 380.0f, 1.0f, GU_RGBA(239, 211, 157, 255));
				uiRect(46.0f, y + 18.0f, 380.0f, 1.0f, GU_RGBA(120, 100, 68, 255));
			}
			std::string left, right;
			pspSaveRow(s_saveChoices, static_cast<size_t>(i), left, right);
			if (left.empty())
				left = "SAVE SLOT";
			left = pspFitTextScaled(left, 240.0f, 0.67f);
			right = pspFitTextScaled(right, 116.0f, 0.58f);
			uiTextScaled(left.c_str(), 54.0f, y, 0.67f, selected
				? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
			const float rw = pspUiTextWidthScaled(right.c_str(), 0.58f);
			uiTextScaled(right.c_str(), 424.0f - rw, y + 1.0f, 0.58f, selected
				? GU_RGBA(239, 211, 157, 255) : GU_RGBA(170, 150, 118, 255));
		}
		if (count > kVisible)
		{
			static PlatformTexture track{}, thumb{};
			static bool trackTried = false, trackOk = false, thumbTried = false, thumbOk = false;
			sceGuEnable(GU_BLEND);
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
			if (pspLoadNamedUiTexture("menu_scroll_bar_vert", track, trackTried, trackOk))
			{
				UiPiece full = { 0, 0, track.width, track.height };
				pspDrawUiPiece(track, full, 432.0f, 74.0f, 8.0f, 126.0f, 0xFFFFFFFFu);
			}
			if (pspLoadNamedUiTexture("menu_scroll_button_vert", thumb, thumbTried, thumbOk))
			{
				const float thumbH = std::max(14.0f, 126.0f * static_cast<float>(kVisible) / static_cast<float>(count));
				const float thumbY = 74.0f + (126.0f - thumbH) * static_cast<float>(first) / static_cast<float>(count - kVisible);
				UiPiece full = { 0, 0, thumb.width, thumb.height };
				pspDrawUiPiece(thumb, full, 432.0f, thumbY, 8.0f, thumbH, 0xFFFFFFFFu);
			}
			sceGuDisable(GU_BLEND);
		}
	}
	uiRect(44.0f, 218.0f, 392.0f, 1.0f, GU_RGBA(185, 143, 78, 255));
	uiHintScaled("CROSS LOAD   CIRCLE BACK", 54.0f, 230.0f, 0.68f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void pspDrawTitleLoad()
{
	pspDrawSaveDialog("LOAD GAME");
}

void pspDrawTitleCredits()
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
	uiRect(46.0f, 44.0f, 388.0f, 184.0f, GU_RGBA(37, 30, 22, 255));
	pspFrame("menu_thick_border", 46.0f, 44.0f, 388.0f, 184.0f);
	const char* heading = "CREDITS";
	pspDaedricTextScaled(heading, 240.0f - pspUiTextWidthScaled(heading, 0.9f) * 0.5f, 62.0f, 0.9f,
		GU_RGBA(239, 211, 157, 255));
	const char* line1 = "THE ORIGINAL CREDITS MOVIE IS NOT CONVERTED FOR PSP.";
	uiTextScaled(line1, 240.0f - pspUiTextWidthScaled(line1, 0.5f) * 0.5f, 112.0f, 0.5f,
		GU_RGBA(205, 184, 145, 255));
	const char* line2 = "IT IS TRACKED WITH THE REMAINING TITLE-SCREEN VIDEO WORK.";
	uiTextScaled(line2, 240.0f - pspUiTextWidthScaled(line2, 0.45f) * 0.5f, 132.0f, 0.45f,
		GU_RGBA(150, 128, 92, 255));
	uiHintScaled("CIRCLE BACK", 196.0f, 190.0f, 0.62f, GU_RGBA(205, 184, 145, 255));
}

void pspDrawConfirm()
{
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(0, 0, 0, 120));
	sceGuDisable(GU_BLEND);
	uiRect(40.0f, 60.0f, 400.0f, 154.0f, GU_RGBA(26, 22, 18, 252));
	pspFrame("menu_thick_border", 40.0f, 60.0f, 400.0f, 154.0f);
	const char* text = s_confirmAction == PSP_MENU_NEW ? "Start a new game?"
		: s_confirmAction == PSP_MENU_SAVE ? "Save game?" : "Quit to the main menu?";
	uiTextScaled(text, 240.0f - pspUiTextWidthScaled(text, 0.76f) * 0.5f, 84.0f, 0.76f, GU_RGBA(255, 242, 211, 255));
	if (s_confirmAction == PSP_MENU_NEW)
	{
		const char* sub = "UNSAVED PROGRESS WILL BE LOST.";
		uiTextScaled(sub, 240.0f - pspUiTextWidthScaled(sub, 0.58f) * 0.5f, 106.0f, 0.58f,
			GU_RGBA(205, 184, 145, 255));
	}
	else if (s_confirmAction == PSP_MENU_SAVE)
	{
		const char* sub = "WRITE YOUR CURRENT PROGRESS.";
		uiTextScaled(sub, 240.0f - pspUiTextWidthScaled(sub, 0.58f) * 0.5f, 106.0f, 0.58f,
			GU_RGBA(205, 184, 145, 255));
	}
	const char* choices[2] = { "No", "Yes" };
	for (int i = 0; i < 2; ++i)
	{
		const float x = 140.0f + i * 110.0f;
		if (i == s_confirmFocus)
			pspFocusRect(x - 6.0f, 130.0f, 80.0f, 24.0f);
		uiText(choices[i], x + 16.0f, 136.0f, GU_RGBA(255, 242, 211, 255));
	}
	uiHintScaled("CROSS OK   CIRCLE BACK", 140.0f, 178.0f, 0.68f, GU_RGBA(205, 184, 145, 255));
}

bool pspPerformSave()
{
	if (!s_session.savePath || !*s_session.savePath)
	{
		s_ownedSavePath = saveNewPath();
		if (!s_ownedSavePath.empty())
			s_session.savePath = s_ownedSavePath.c_str();
	}
	const bool saved = s_session.savePath && *s_session.savePath && s_session.save();
	s_menuNotice = !saved;
	if (saved)
	{
		logf("menu: saved %s", s_session.savePath);
		pspMenuShareSaves();
	}
	else
		logf("menu: save failed");
	return saved;
}

void drawPspMenu()
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	if (s_menuMode == 1 || s_menuMode == 2)
	{
		pspDrawSaveDialog(s_menuMode == 2 ? "CHOOSE SAVE" : "LOAD GAME");
	}
	else
	{
		// (the original menu lets the paused scene show through; Morrowind.ini's menu transparency becomes this dim)
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		const int backdrop = std::max(0, std::min(100, g_menuTransparency));
		uiRect(0.0f, 0.0f, 480.0f, 272.0f,
			GU_RGBA(0, 0, 0, static_cast<unsigned>(100 - backdrop) * 255u / 100u));
		sceGuDisable(GU_BLEND);
		pspDrawMenuButtons(true);
		if (s_menuNotice)
			uiText("SAVE FAILED", 330.0f, 244.0f, GU_RGBA(232, 104, 84, 255));
		if (s_confirmAction >= 0)
			pspDrawConfirm();
	}
	sceGuEnable(GU_DEPTH_TEST);
}

int pspOptionRows(int tab)
{
	static const int counts[] = { 5, 2, 2, 8 };
	return counts[std::max(0, std::min(3, tab))];
}

void pspChangeOption(Session& session, int direction)
{
	if (!direction)
		return;
	switch (s_optionsTab)
	{
	case 0:
		switch (s_optionsFocus)
		{
		case 0: session.difficulty = std::max(-100, std::min(100, session.difficulty + direction * 10)); break;
		case 1: session.combatMode = session.combatMode == Session::COMBAT_VANILLA
			? Session::COMBAT_GBAC : Session::COMBAT_VANILLA; break;
		case 2: session.hitIndicators = !session.hitIndicators; break;
		case 3: session.bestAttack = !session.bestAttack; break;
		case 4: g_subtitles = !g_subtitles; break;
		}
		break;
	case 1:
		if (s_optionsFocus == 0)
			session.effectsVolume = std::max(0, std::min(100, session.effectsVolume + direction * 10));
		else
			session.musicVolume = std::max(0, std::min(100, session.musicVolume + direction * 10));
		break;
	case 2:
		if (s_optionsFocus == 0)
		{
			static const int order[] = { Session::VIEW_AUTO, Session::VIEW_MAX, Session::VIEW_MID, Session::VIEW_MIN };
			int at = 0;
			for (int k = 0; k < 4; ++k)
				if (order[k] == session.viewMode)
					at = k;
			session.viewMode = order[(at + (direction > 0 ? 1 : 3)) % 4];
		}
		else
			g_menuTransparency = std::max(0, std::min(100, g_menuTransparency + direction * 10));
		break;
	case 3:
		if (s_optionsFocus >= 3 && s_optionsFocus < 8)
		{
			int* binds[5] = { &g_pspBindUse, &g_pspBindCast, &g_pspBindReady, &g_pspBindJump, &g_pspBindPov };
			int* bind = binds[s_optionsFocus - 3];
			const int current = std::max(0, std::min(4, *bind));
			const int next = (current + (direction > 0 ? 1 : 4)) % 5;
			for (int i = 0; i < 5; ++i)
				if (binds[i] != bind && *binds[i] == next)
					*binds[i] = current;
			*bind = next;
			break;
		}
		switch (s_optionsFocus)
		{
		case 0: g_lookSpeed = std::max(kLookMinPct, std::min(kLookMaxPct, g_lookSpeed + direction * kLookStepPct)); break;
		case 1: g_stickZonePct = std::max(kStickZoneMinPct, std::min(kStickZoneMaxPct, g_stickZonePct + direction * kStickZoneStepPct)); break;
		case 2: g_invertY = !g_invertY; break;
		}
		break;
	}
	pspInputSetDeadZone(g_stickZonePct / 100.0f);
	audioSetScales(session.effectsVolume / 100.0f, session.musicVolume / 100.0f);
#if defined(MWPSP_PROFILE)
	logf("options: changed tab %d row %d -> viewMode %d transparency %d", s_optionsTab, s_optionsFocus,
		session.viewMode, g_menuTransparency);
#endif
	session.saveSettings();
}

void pspDefaultOptions(Session& session)
{
	switch (s_optionsTab)
	{
	case 0:
		session.difficulty = 0;
		session.combatMode = Session::COMBAT_VANILLA;
		session.hitIndicators = false;
		session.bestAttack = false;
		g_subtitles = true;
		break;
	case 1:
		session.effectsVolume = session.musicVolume = 100;
		break;
	case 2:
		session.viewMode = Session::VIEW_AUTO;
		g_menuTransparency = 57;
		break;
	case 3:
		g_lookSpeed = kLookDefaultPct;
		g_stickZonePct = kStickZoneDefaultPct;
		g_invertY = false;
		g_pspBindUse = 0; g_pspBindCast = 1; g_pspBindReady = 2; g_pspBindJump = 3; g_pspBindPov = 4;
		break;
	}
	pspInputSetDeadZone(g_stickZonePct / 100.0f);
	audioSetScales(session.effectsVolume / 100.0f, session.musicVolume / 100.0f);
	session.saveSettings();
#if defined(MWPSP_PROFILE)
	logf("options: reset tab %d", s_optionsTab);
#endif
}

void drawPspOptions()
{
	static const char* const tabs[] = { "Prefs", "Audio", "Video", "Controls" };
	static const char* const labels[4][8] = {
		{ "Difficulty", "Combat Hits", "Hit Numbers", "Use Best Attack", "Subtitles", "", "", "" },
		{ "Effects Volume", "Music Volume", "", "", "", "", "", "" },
		{ "View Distance", "Menu Transparency", "", "", "", "", "", "" },
		{ "Look Sensitivity", "Analog Dead Zone", "Invert Look", "Use / Attack", "Cast / Sneak",
			"Ready", "Jump", "POV" }
	};
	char value[40];
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
	// (the two hint rows end below the old 222 px panel; keep them inside the frame)
	uiRect(58.0f, 30.0f, 364.0f, 232.0f, GU_RGBA(37, 30, 22, 255));
	pspFrame("menu_thin_border", 58.0f, 30.0f, 364.0f, 232.0f);
	uiText("Options", 78.0f, 39.0f, GU_RGBA(239, 211, 157, 255));
	for (int tab = 0; tab < 4; ++tab)
	{
		const float x = 76.0f + tab * 88.0f;
		if (tab == s_optionsTab)
			pspFocusRect(x - 4.0f, 68.0f, 82.0f, 22.0f);
		uiTextScaled(tabs[tab], x, 72.0f, 0.72f, tab == s_optionsTab
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	for (int row = 0; row < pspOptionRows(s_optionsTab); ++row)
	{
		const bool bindings = s_optionsTab == 3;
		const float y = bindings ? 96.0f + row * 14.0f : 104.0f + row * 24.0f;
		if (row == s_optionsFocus)
			pspFocusRect(72.0f, y - (bindings ? 2.0f : 3.0f), 336.0f, bindings ? 13.0f : 22.0f);
		uiText(labels[s_optionsTab][row], 82.0f, y, row == s_optionsFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		bool numeric = false, toggle = false;
		float fraction = 0.0f;
		switch (s_optionsTab)
		{
		case 0:
			switch (row)
			{
			case 0:
				std::snprintf(value, sizeof(value), "%d", s_session.difficulty);
				numeric = true;
				fraction = (s_session.difficulty + 100) / 200.0f;
				break;
			case 1: std::snprintf(value, sizeof(value), "%s", s_session.combatMode == Session::COMBAT_GBAC ? "GLANCING + CRITS" : "VANILLA"); break;
			case 2:
				std::snprintf(value, sizeof(value), "%s", s_session.hitIndicators ? "ON" : "OFF");
				toggle = true;
				break;
			case 3:
				std::snprintf(value, sizeof(value), "%s", s_session.bestAttack ? "ON" : "OFF");
				toggle = true;
				break;
			default:
				std::snprintf(value, sizeof(value), "%s", g_subtitles ? "ON" : "OFF");
				toggle = true;
				break;
			}
			break;
		case 1:
			std::snprintf(value, sizeof(value), "%d%%", row == 0 ? s_session.effectsVolume : s_session.musicVolume);
			fraction = (row == 0 ? s_session.effectsVolume : s_session.musicVolume) / 100.0f;
			numeric = true;
			break;
		case 2:
			if (row == 0)
			{
				static const char* const viewNames[] = { "MIN", "AUTO", "MAX", "MID" };
				std::snprintf(value, sizeof(value), "%s",
					viewNames[std::max(0, std::min(3, s_session.viewMode))]);
			}
			else
			{
				std::snprintf(value, sizeof(value), "%d%%", g_menuTransparency);
				fraction = g_menuTransparency / 100.0f;
				numeric = true;
			}
			break;
		default:
			switch (row)
			{
			case 0:
				std::snprintf(value, sizeof(value), "%d%%", g_lookSpeed);
				numeric = true;
				fraction = (g_lookSpeed - kLookMinPct) / static_cast<float>(kLookMaxPct - kLookMinPct);
				break;
			case 1:
				std::snprintf(value, sizeof(value), "%d%%", g_stickZonePct);
				numeric = true;
				fraction = (g_stickZonePct - kStickZoneMinPct)
					/ static_cast<float>(kStickZoneMaxPct - kStickZoneMinPct);
				break;
			case 2:
				std::snprintf(value, sizeof(value), "%s", g_invertY ? "ON" : "OFF");
				toggle = true;
				break;
			default:
			{
				static const char* const buttonNames[] = { "CROSS", "CIRCLE", "SQUARE", "TRIANGLE", "SELECT" };
				const int binds[5] = { g_pspBindUse, g_pspBindCast, g_pspBindReady, g_pspBindJump, g_pspBindPov };
				const int index = std::max(0, std::min(4, binds[std::max(0, std::min(4, row - 3))]));
				std::snprintf(value, sizeof(value), "%s", buttonNames[index]);
				break;
			}
			}
			break;
		}
		const unsigned int valueColor = GU_RGBA(239, 211, 157, 255);
		if (numeric)
		{
			// Original options sliders: a dark track, gold filled share and a bright thumb; the value sits above.
			fraction = std::max(0.0f, std::min(1.0f, fraction));
			uiText(value, 408.0f - pspUiTextWidth(value), y, valueColor);
			const float sx = 286.0f, sw = 122.0f, sy = y + 13.0f;
			uiRect(sx, sy, sw, 5.0f, GU_RGBA(12, 10, 8, 255));
			uiRect(sx + 1.0f, sy + 1.0f, (sw - 2.0f) * fraction, 3.0f, GU_RGBA(185, 143, 78, 255));
			uiRect(sx + 1.0f + (sw - 4.0f) * fraction, sy - 2.0f, 4.0f, 9.0f, GU_RGBA(255, 242, 211, 255));
		}
		else if (toggle)
		{
			// Boolean rows: the original-style checkbox with a filled gold square when on, plus ON/OFF.
			const bool on = g_subtitles;
			const bool hitIndicators = s_session.hitIndicators;
			const bool bestAttack = s_session.bestAttack;
			const bool invert = g_invertY;
			bool checked = false;
			if (s_optionsTab == 0)
				checked = row == 2 ? hitIndicators : row == 3 ? bestAttack : on;
			else
				checked = invert;
			const float bx = 388.0f, by = y, bs = 14.0f;
			static PlatformTexture onDot{}, offDot{};
			static bool onDotTried = false, onDotOk = false, offDotTried = false, offDotOk = false;
			const bool haveOn = pspLoadNamedUiTexture("menu_on_dot", onDot, onDotTried, onDotOk) && onDot.data;
			const bool haveOff = pspLoadNamedUiTexture("menu_off_dot", offDot, offDotTried, offDotOk) && offDot.data;
			if (haveOn && haveOff)
			{
				sceGuEnable(GU_BLEND);
				sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
				const PlatformTexture& dot = checked ? onDot : offDot;
				const UiPiece full = { 0, 0, dot.width, dot.height };
				pspDrawUiPiece(dot, full, bx, by, bs, bs, 0xFFFFFFFFu);
				sceGuDisable(GU_BLEND);
#if defined(MWPSP_PROFILE)
				static bool loggedDots;
				if (!loggedDots)
				{
					logf("options: original checkbox dots %dx%d", onDot.width, onDot.height);
					loggedDots = true;
				}
#endif
			}
			else
			{
				uiRect(bx, by, bs, bs, GU_RGBA(12, 10, 8, 255));
				const unsigned int gold = GU_RGBA(185, 143, 78, 255);
				uiRect(bx, by, bs, 1.0f, gold);
				uiRect(bx, by + bs - 1.0f, bs, 1.0f, gold);
				uiRect(bx, by, 1.0f, bs, gold);
				uiRect(bx + bs - 1.0f, by, 1.0f, bs, gold);
				if (checked)
					uiRect(bx + 2.0f, by + 2.0f, bs - 4.0f, bs - 4.0f, GU_RGBA(239, 211, 157, 255));
			}
			uiText(value, bx - 8.0f - pspUiTextWidth(value), y, valueColor);
		}
		else
			uiText(value, 408.0f - pspUiTextWidth(value), y, valueColor);
	}
	if (s_optionsTab == 3)
	{
		// Binding rows above; movement/menu buttons stay fixed.
		uiHintScaled("NUB LOOK  L/R MOVE  DPAD QUICK  START MENU  MENUS FIXED", 70.0f, 204.0f, 0.52f,
			GU_RGBA(205, 184, 145, 255));
	}
	// A footer strip and rule keep the hint badges clear of the last option row (they used to crowd "Subtitles").
	uiRect(64.0f, 220.0f, 352.0f, 38.0f, GU_RGBA(26, 22, 17, 255));
	uiRect(72.0f, 220.0f, 336.0f, 1.0f, GU_RGBA(185, 143, 78, 255));
	// Plain small text here, not the button badges: the badges sat above this line's baseline and made the footer
	// read as a scatter of squares. The original options window names the controls in text as well.
	uiHintScaled("L/R PAGE   UP/DOWN CHOOSE   LEFT/RIGHT CHANGE", 70.0f, 226.0f, 0.6f,
		GU_RGBA(205, 184, 145, 255));
	uiHintScaled("SQUARE DEFAULTS   CIRCLE BACK", 112.0f, 242.0f, 0.6f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

int pspArrestChoiceCount(const Session& session)
{
	return session.w.itemCount("gold_001") >= session.w.bounty ? 3 : 2;
}

int pspDeathChoiceCount(const Session& session)
{
	if (!session.deathSave.empty())
		return session.deathAnySave ? 2 : 1;
	return 1;
}

void drawPspArrest()
{
	static const char* const labels[] = { "PAY THE FINE", "GO TO JAIL", "RESIST ARREST" };
	const bool canPay = s_session.w.itemCount("gold_001") >= s_session.w.bounty;
	const int count = pspArrestChoiceCount(s_session);
	if (s_arrestFocus >= count)
		s_arrestFocus = count - 1;
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(42.0f, 50.0f, 396.0f, 184.0f, GU_RGBA(18, 15, 12, 240));
	pspFrame("menu_thick_border", 42.0f, 50.0f, 396.0f, 184.0f);
	uiText("GUARD", 66.0f, 70.0f, GU_RGBA(239, 211, 157, 255));
	char message[128];
	std::snprintf(message, sizeof(message), "Stop! Your bounty is %d gold.", s_session.w.bounty);
	uiText(message, 66.0f, 97.0f, GU_RGBA(255, 242, 211, 255));
	uiText("Pay the court, serve time, or resist.", 66.0f, 116.0f, GU_RGBA(205, 184, 145, 255));
	for (int i = 0; i < count; ++i)
	{
		const int choice = canPay ? i : i + 1;
		const float y = 145.0f + i * 22.0f;
		if (i == s_arrestFocus)
			pspFocusRect(62.0f, y - 3.0f, 356.0f, 18.0f);
		if (choice == 0)
		{
			char fine[40];
			std::snprintf(fine, sizeof(fine), "PAY %d GOLD", s_session.w.bounty);
			uiText(fine, 74.0f, y, i == s_arrestFocus
				? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		}
		else
			uiText(labels[choice], 74.0f, y, i == s_arrestFocus
				? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	uiText("UP/DOWN CHOOSE  CROSS CONFIRM", 92.0f, 210.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void pspResolveArrest(Session& session)
{
	const bool canPay = session.w.itemCount("gold_001") >= session.w.bounty;
	const int count = pspArrestChoiceCount(session);
	if (s_arrestFocus >= count)
		s_arrestFocus = count - 1;
	const int choice = canPay ? s_arrestFocus : s_arrestFocus + 1;
	auto calmNonAggressors = [&]() {
		session.w.forLoadedRefs([&](int i) {
			Ref& ref = session.w.refs[i];
			if (ref.ai == AI_COMBAT && !ref.aggressor)
			{
				ref.ai = AI_IDLE;
				if (Actor* actor = session.w.actorOf(i))
					actor->showWeapon = false;
			}
		});
	};
	if (choice == 0)
	{
		const int bounty = session.w.bounty;
		session.w.removeItem("gold_001", bounty);
		session.w.bounty = 0;
		session.w.crimePaid();
		calmNonAggressors();
		session.playSound(-1, "Item Gold Down");
		session.closeScreen();
	}
	else if (choice == 1)
	{
		calmNonAggressors();
		session.closeScreen();
		session.goToJail();
	}
	else
	{
		if (session.arrestingGuard >= 0)
			session.makeHostile(session.arrestingGuard);
		session.closeScreen();
	}
	session.w.globals["pccrimelevel"] = static_cast<float>(session.w.bounty);
}

void drawPspDeath()
{
	const int count = pspDeathChoiceCount(s_session);
	if (s_deathFocus >= count)
		s_deathFocus = count - 1;
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(48.0f, 50.0f, 384.0f, 180.0f, GU_RGBA(18, 15, 12, 240));
	pspFrame("menu_thick_border", 48.0f, 50.0f, 384.0f, 180.0f);
	uiText("YOU HAVE DIED", 72.0f, 72.0f, GU_RGBA(239, 211, 157, 255));
	uiText(s_session.deathAnySave ? "LOAD A SAVE TO CONTINUE." : "THERE ARE NO SAVES TO LOAD.",
		72.0f, 99.0f, GU_RGBA(205, 184, 145, 255));
	for (int i = 0; i < count; ++i)
	{
		const int choice = !s_session.deathSave.empty() ? i : (s_session.deathAnySave ? 1 : 2);
		const char* label = choice == 0 ? "LOAD LAST SAVE" : choice == 1 ? "CHOOSE A SAVE" : "NEW GAME";
		const float y = 139.0f + i * 26.0f;
		if (i == s_deathFocus)
			pspFocusRect(64.0f, y - 3.0f, 352.0f, 20.0f);
		uiText(label, 76.0f, y, i == s_deathFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	uiText("UP/DOWN CHOOSE  CROSS CONFIRM", 98.0f, 192.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void pspChooseDeathAction(Session& session)
{
	const int count = pspDeathChoiceCount(session);
	if (s_deathFocus >= count)
		s_deathFocus = count - 1;
	if (!session.deathSave.empty() && s_deathFocus == 0)
	{
		session.reloadPath = session.deathSave;
		session.wantReload = true;
		return;
	}
	const int chooseSaveIndex = session.deathSave.empty() ? 0 : 1;
	if (session.deathAnySave && s_deathFocus == chooseSaveIndex)
	{
		s_saveChoices = savesList(s_dataRoot.c_str());
		s_saveFocus = 0;
		s_menuMode = 2;
		session.openScreen(SCR_GAMEMENU);
		return;
	}
	// Morrowind's Start over uses the autosave slot path as a sentinel; Session::start receives the configured
	// new-game cell so chargen and its scripted opening are run again without loading or overwriting that slot.
	session.reloadPath = kAutosavePath;
	session.wantReload = true;
}

void drawPspEnd()
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(42.0f, 38.0f, 396.0f, 196.0f, GU_RGBA(18, 15, 12, 240));
	pspFrame("menu_thick_border", 42.0f, 38.0f, 396.0f, 196.0f);
	uiText("RELEASED", 66.0f, 58.0f, GU_RGBA(239, 211, 157, 255));
	uiText("YOU ARE FREE TO CONTINUE EXPLORING VvARDENFELL.", 66.0f, 92.0f, GU_RGBA(255, 242, 211, 255));
	uiText("CROSS CONTINUE", 174.0f, 184.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

const char* pspAttributeIconKey(int index)
{
	static const char* keys[8] = { "attribute_strength", "attribute_int", "attribute_wilpower",
		"attribute_agility", "attribute_speed", "attribute_endurance", "attribute_personality", "attribute_luck" };
	return index >= 0 && index < 8 ? keys[index] : nullptr;
}

const char* pspSkillIconKey(int index)
{
	static const char* keys[27] = { "combat_block", "combat_armor", "combat_mediumarmor", "combat_heavyarmor",
		"combat_blunt", "combat_longblade", "combat_axe", "combat_spear", "combat_athletics", "magic_enchant",
		"magic_destruction", "magic_alteration", "magic_illusion", "magic_conjuration", "magic_mysticism",
		"magic_restoration", "magic_alchemy", "magic_unarmored", "stealth_security", "stealth_sneak",
		"stealth_acrobatics", "stealth_lightarmor", "stealth_shortblade", "stealth_marksman", "stealth_mercantile",
		"stealth_speechcraft", "stealth_handtohand" };
	return index >= 0 && index < 27 ? keys[index] : nullptr;
}

// Draw one of the stats/class icons (the original icons\k pictures), loading it on first use.
void pspDrawStatIcon(int slot, const char* key, float x, float y, float size)
{
	if (!key || slot < 0 || slot >= 35)
		return;
	if (!s_statIconTried[slot])
	{
		s_statIconTried[slot] = true;
		if (pspEnsureUiTheme())
		{
			auto it = s_uiTheme.keyIcons.find(key);
			if (it != s_uiTheme.keyIcons.end() && !it->second.file.empty())
				s_statIconOk[slot] = texImportFile(&s_statIcons[slot], (s_dataRoot + "/" + it->second.file).c_str());
		}
	}
	if (!s_statIconOk[slot] || !s_statIcons[slot].data)
		return;
#if defined(MWPSP_PROFILE)
	static bool loggedStatIcons;
	if (!loggedStatIcons)
	{
		logf("stats: attribute and skill icons from icons/k");
		loggedStatIcons = true;
	}
#endif
	UiPiece full = { 0, 0, s_statIcons[slot].width, s_statIcons[slot].height };
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	pspDrawUiPiece(s_statIcons[slot], full, x, y, size, size, 0xFFFFFFFFu);
	sceGuDisable(GU_BLEND);
}

void drawPspStats()
{
	const PlayerStats& stats = s_session.w.stats;
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
	uiRect(34.0f, 24.0f, 412.0f, 224.0f, GU_RGBA(37, 30, 22, 255));
	pspFrame("menu_thick_border", 34.0f, 24.0f, 412.0f, 224.0f);
	uiRect(42.0f, 46.0f, 396.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("CHARACTER STATS", 54.0f, 31.0f, GU_RGBA(239, 211, 157, 255));
	char line[96];
	if (s_statsPage == 0)
	{
		std::snprintf(line, sizeof(line), "LEVEL %d  %s", stats.level, stats.name.c_str());
		uiText(line, 54.0f, 57.0f, GU_RGBA(255, 242, 211, 255));
		std::snprintf(line, sizeof(line), "HEALTH %.0f/%.0f", stats.health, stats.healthMax);
		uiText(line, 54.0f, 78.0f, GU_RGBA(205, 184, 145, 255));
		std::snprintf(line, sizeof(line), "MAGICKA %.0f/%.0f", stats.magicka, stats.magickaMax);
		uiText(line, 258.0f, 78.0f, GU_RGBA(205, 184, 145, 255));
		std::snprintf(line, sizeof(line), "FATIGUE %.0f/%.0f", stats.fatigue, stats.fatigueMax);
		uiText(line, 54.0f, 96.0f, GU_RGBA(205, 184, 145, 255));
		uiText("ATTRIBUTES", 54.0f, 119.0f, GU_RGBA(239, 211, 157, 255));
		for (int i = 0; i < 8; ++i)
		{
			const float x = (i & 1) ? 258.0f : 54.0f, y = 143.0f + (i / 2) * 21.0f;
			pspDrawStatIcon(i, pspAttributeIconKey(i), x, y - 1.0f, 14.0f);
			std::snprintf(line, sizeof(line), "%s %d", attrName(s_session.w, i).c_str(), stats.attributes[i]);
			uiText(line, x + 18.0f, y, GU_RGBA(205, 184, 145, 255));
		}
	}
	else
	{
		const int first = (s_statsPage - 1) * 9;
		const int last = std::min(first + 9, 27);
		s_statsSkillFocus = std::max(first, std::min(s_statsSkillFocus, last - 1));
		std::snprintf(line, sizeof(line), "SKILLS %d/3  LEVEL %d", s_statsPage, stats.level);
		uiText(line, 54.0f, 57.0f, GU_RGBA(255, 242, 211, 255));
		if (s_statsSkillFocus >= 0 && s_statsSkillFocus < 27)
		{
			const SkillDef& skill = s_session.w.game.skills[s_statsSkillFocus];
			const ClassDef* cls = s_session.w.playerClass();
			bool major = false, minor = false;
			if (cls)
				for (int k = 0; k < 5; ++k)
				{
					major |= cls->major[k] == s_statsSkillFocus;
					minor |= cls->minor[k] == s_statsSkillFocus;
				}
			std::string detail = attrName(s_session.w, skill.attribute);
			detail += major ? "  MAJOR" : minor ? "  MINOR" : "  MISCELLANEOUS";
			uiTextScaled(detail.c_str(), 430.0f - pspUiTextWidthScaled(detail.c_str(), 0.55f), 55.0f, 0.55f,
				GU_RGBA(185, 143, 78, 255));
		}
		for (int i = first; i < last; ++i)
		{
			const float need = s_session.skillNeed(i);
			const int progress = stats.skills[i] >= 100 || need <= 0.0f ? 100
				: std::max(0, std::min(99, static_cast<int>(100.0f * stats.skillProgress[i] / need)));
			const float y = 77.0f + (i - first) * 17.0f;
			if (i == s_statsSkillFocus)
				pspFocusRect(48.0f, y - 2.0f, 384.0f, 16.0f);
			pspDrawStatIcon(8 + i, pspSkillIconKey(i), 54.0f, y - 1.0f, 14.0f);
			std::snprintf(line, sizeof(line), "%-17.17s %3d %2d%%", skillName(s_session.w, i).c_str(),
				stats.skills[i], progress);
			uiText(line, 72.0f, y, i == s_statsSkillFocus
				? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		}
	}
	if (s_statsSkillTooltip && s_statsPage > 0 && s_statsSkillFocus >= 0 && s_statsSkillFocus < 27)
	{
		const SkillDef& skill = s_session.w.game.skills[s_statsSkillFocus];
		const std::string title = skillName(s_session.w, s_statsSkillFocus);
		uiRect(62.0f, 62.0f, 356.0f, 146.0f, GU_RGBA(18, 15, 12, 248));
		pspFrame("menu_thick_border", 62.0f, 62.0f, 356.0f, 146.0f);
		pspGothicBigTextScaled(title.c_str(), 78.0f, 74.0f, 0.72f, GU_RGBA(239, 211, 157, 255));
		std::vector<std::string> descLines = pspBookLines(skill.desc, 58);
		for (size_t i = 0; i < descLines.size() && i < 6; ++i)
			uiTextScaled(descLines[i].c_str(), 78.0f, 98.0f + i * 13.0f, 0.58f,
				GU_RGBA(239, 232, 215, 255));
		if (descLines.empty())
			uiTextScaled("NO DESCRIPTION AVAILABLE", 78.0f, 100.0f, 0.58f, GU_RGBA(150, 140, 120, 255));
#if defined(MWPSP_PROFILE)
		static bool loggedSkillTip;
		if (!loggedSkillTip)
		{
			logf("stats: skill tooltip %s", title.c_str());
			loggedSkillTip = true;
		}
#endif
	}
	uiText("L/R PAGE", 54.0f, 230.0f, GU_RGBA(205, 184, 145, 255));
	uiText("CIRCLE BACK", 337.0f, 230.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspMagic()
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
	// (tall enough to hold the action hints at the bottom: they were drawn below the old 224 px panel)
	uiRect(34.0f, 24.0f, 412.0f, 240.0f, GU_RGBA(37, 30, 22, 255));
	pspFrame("menu_thick_border", 34.0f, 24.0f, 412.0f, 240.0f);
	uiRect(42.0f, 46.0f, 396.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("SPELLS AND POWERS", 54.0f, 31.0f, GU_RGBA(239, 211, 157, 255));
	char line[96];
	std::snprintf(line, sizeof(line), "MP %.0f/%.0f", s_session.w.stats.magicka,
		s_session.w.stats.magickaMax);
	uiText(line, 350.0f, 31.0f, GU_RGBA(205, 184, 145, 255));
	const std::vector<std::string> choices = pspMagicChoices(s_session);
	const int count = static_cast<int>(choices.size());
	if (count == 0)
		uiText("NO SPELLS OR ENCHANTED ITEMS", 60.0f, 88.0f, GU_RGBA(205, 184, 145, 255));
	else
	{
		const int visibleRows = 8;
		s_magicFocus = std::max(0, std::min(s_magicFocus, count - 1));
		const int first = std::max(0, std::min(s_magicFocus - 3, count - visibleRows));
		const int last = std::min(count, first + visibleRows);
		for (int i = first; i < last; ++i)
		{
			const float y = 61.0f + (i - first) * 17.0f;
			if (i == s_magicFocus)
				pspFocusRect(48.0f, y - 2.0f, 384.0f, 17.0f);
			const std::string& id = choices[i];
			const bool item = id.compare(0, 5, "item:") == 0;
			const std::string key = item ? id.substr(5) : id;
			int icon = -1;
			if (item)
			{
				const Object* object = s_session.w.game.object(key);
				if (object)
					icon = object->iconIx;
				std::string name = object ? object->name.str() : key;
				if (id == s_session.w.stats.selectedSpell)
					name = "* " + name;
				if (icon >= 0)
					pspDrawItemIcon(icon, 58.0f, y - 2.0f, 16.0f);
				uiText(name.c_str(), 78.0f, y, i == s_magicFocus
					? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
			}
			else
			{
				auto spell = s_session.w.game.spells.find(key);
				std::string name = spell != s_session.w.game.spells.end() ? spell->second.name : key;
				if (spell != s_session.w.game.spells.end() && !spell->second.effects.empty())
				{
					auto effect = s_session.w.game.magicEffects.find(spell->second.effects[0].effect);
					if (effect != s_session.w.game.magicEffects.end())
						icon = effect->second.iconIx;
				}
				if (id == s_session.w.stats.selectedSpell)
					name = "* " + name;
				if (icon >= 0)
					pspDrawItemIcon(icon, 58.0f, y - 2.0f, 16.0f);
				uiText(name.c_str(), 78.0f, y, i == s_magicFocus
					? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
			}
		}
		const std::string& selected = choices[s_magicFocus];
		const SpellDef* selectedSpell = nullptr;
		if (selected.compare(0, 5, "item:") == 0)
		{
			const Object* object = s_session.w.game.object(selected.substr(5));
			if (object && !object->ench.empty())
			{
				auto ench = s_session.w.game.spells.find(object->ench.str());
				if (ench != s_session.w.game.spells.end())
					selectedSpell = &ench->second;
			}
			uiTextScaled("ENCHANTED ITEM", 54.0f, 224.0f, 0.6f, GU_RGBA(205, 184, 145, 255));
		}
		else
		{
			auto spell = s_session.w.game.spells.find(selected);
			if (spell != s_session.w.game.spells.end())
			{
				selectedSpell = &spell->second;
				if (spell->second.type == 5)
					uiTextScaled("POWER  ONCE PER DAY", 54.0f, 224.0f, 0.6f, GU_RGBA(205, 184, 145, 255));
				else
				{
					std::snprintf(line, sizeof(line), "COST %d MP   CHANCE %d%%", spell->second.cost,
						s_session.castChance(spell->second));
					uiTextScaled(line, 54.0f, 224.0f, 0.6f, GU_RGBA(205, 184, 145, 255));
				}
			}
		}
		if (selectedSpell)
		{
			std::string effectLine;
			for (size_t ei = 0; ei < selectedSpell->effects.size(); ++ei)
			{
				const SpellEffect& e = selectedSpell->effects[ei];
				std::string part = s_session.effectLabel(e.effect, e.skill, e.attribute);
				const auto effect = s_session.w.game.magicEffects.find(e.effect);
				const int flags = effect != s_session.w.game.magicEffects.end() ? effect->second.flags : 0;
				if (!(flags & 0x8) && (e.min || e.max))
				{
					char amount[32];
					if (e.min == e.max)
						std::snprintf(amount, sizeof(amount), " %d", e.min);
					else
						std::snprintf(amount, sizeof(amount), " %d-%d", e.min, e.max);
					part += amount;
				}
				if (!(flags & 0x4) && e.duration > 1)
				{
					char duration[24];
					std::snprintf(duration, sizeof(duration), " %ds", e.duration);
					part += duration;
				}
				if (!effectLine.empty())
					effectLine += ", ";
				effectLine += part;
				if (effectLine.size() > 62)
					break;
			}
			if (effectLine.size() > 64)
				effectLine.resize(62), effectLine += "..";
			if (!effectLine.empty())
				uiTextScaled(effectLine.c_str(), 54.0f, 204.0f, 0.55f, GU_RGBA(230, 215, 187, 255));
		}
	}
	uiHintScaled("SELECT+DPAD QUICK   SQUARE READY   CIRCLE BACK", 46.0f, 241.0f, 0.52f,
		GU_RGBA(205, 184, 145, 255));
	if (s_magicTooltip && count > 0)
	{
		const std::string& picked = choices[s_magicFocus];
		const bool item = picked.compare(0, 5, "item:") == 0;
		const std::string key = item ? picked.substr(5) : picked;
		const SpellDef* spell = nullptr;
		if (item)
		{
			const Object* object = s_session.w.game.object(key);
			if (object && !object->ench.empty())
			{
				auto ench = s_session.w.game.spells.find(object->ench.str());
				if (ench != s_session.w.game.spells.end())
					spell = &ench->second;
			}
		}
		else
		{
			auto found = s_session.w.game.spells.find(key);
			if (found != s_session.w.game.spells.end())
				spell = &found->second;
		}
		uiRect(96.0f, 72.0f, 288.0f, 132.0f, GU_RGBA(18, 15, 12, 248));
		pspFrame("menu_thick_border", 96.0f, 72.0f, 288.0f, 132.0f);
		uiTextScaled("EFFECTS", 112.0f, 82.0f, 0.62f, GU_RGBA(239, 211, 157, 255));
		int lineNo = 0;
		if (spell)
		{
			static const char* const ranges[] = { "Self", "Touch", "Target" };
			for (const SpellEffect& e : spell->effects)
			{
				if (lineNo >= 7)
					break;
				std::string part = s_session.effectLabel(e.effect, e.skill, e.attribute);
				const auto me = s_session.w.game.magicEffects.find(e.effect);
				const int flags = me != s_session.w.game.magicEffects.end() ? me->second.flags : 0;
				char amount[32];
				if (!(flags & 0x8) && (e.min || e.max))
				{
					if (e.min == e.max)
						std::snprintf(amount, sizeof(amount), " %d", e.min);
					else
						std::snprintf(amount, sizeof(amount), " %d-%d", e.min, e.max);
					part += amount;
				}
				if (!(flags & 0x4) && e.duration > 1)
				{
					std::snprintf(amount, sizeof(amount), " %ds", e.duration);
					part += amount;
				}
				if (e.area > 0)
				{
					std::snprintf(amount, sizeof(amount), " %dft", e.area);
					part += amount;
				}
				part += " on ";
				part += ranges[e.range >= 0 && e.range < 3 ? e.range : 0];
				if (part.size() > 42)
					part.resize(42);
				uiTextScaled(part.c_str(), 112.0f, 102.0f + lineNo * 13.0f, 0.52f,
					GU_RGBA(255, 242, 211, 255));
				++lineNo;
			}
		}
		if (lineNo == 0)
			uiTextScaled("NO EFFECTS", 112.0f, 104.0f, 0.55f, GU_RGBA(205, 184, 145, 255));
#if defined(MWPSP_PROFILE)
		static bool loggedMagicTooltip;
		if (!loggedMagicTooltip)
		{
			logf("magic: effect tooltip %s", spell ? spell->name.c_str() : key.c_str());
			loggedMagicTooltip = true;
		}
#endif
	}
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspMapArrow(float x, float y, float yaw)
{
	static PlatformTexture arrowTexture{};
	static bool arrowTried = false, arrowOk = false;
	if (pspLoadNamedUiTexture("menu_compass_large", arrowTexture, arrowTried, arrowOk) && arrowTexture.data)
	{
#if defined(MWPSP_PROFILE)
		static bool loggedArrow;
		if (!loggedArrow)
		{
			logf("map: original player arrow menu_compass_large %dx%d", arrowTexture.width, arrowTexture.height);
			loggedArrow = true;
		}
#endif
		const float fx = std::sin(yaw), fy = -std::cos(yaw);
		const float rx = -fy, ry = fx;
		const float half = 8.0f;
		const float u1 = static_cast<float>(arrowTexture.width), v1 = static_cast<float>(arrowTexture.height);
		const unsigned int white = 0xFFFFFFFFu;
		// The original map arrow points up its picture; rotate the textured quad to the player's heading.
		const UiTexVertex vertices[4] = {
			{ 0.0f, 0.0f, white, x - rx * half + fx * half, y - ry * half + fy * half, 0.0f },
			{ u1, 0.0f, white, x + rx * half + fx * half, y + ry * half + fy * half, 0.0f },
			{ u1, v1, white, x + rx * half - fx * half, y + ry * half - fy * half, 0.0f },
			{ 0.0f, v1, white, x - rx * half - fx * half, y - ry * half - fy * half, 0.0f }
		};
		pspBindUiTexture(arrowTexture);
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		pspReserveDrawList(sizeof(vertices) + 64);
		UiTexVertex* out = static_cast<UiTexVertex*>(sceGuGetMemory(sizeof(vertices)));
		std::memcpy(out, vertices, sizeof(vertices));
		sceGuDrawArray(GU_TRIANGLE_FAN, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
			4, nullptr, out);
		sceGuDisable(GU_BLEND);
		sceGuDisable(GU_TEXTURE_2D);
		return;
	}
	const float fx = std::sin(yaw), fy = -std::cos(yaw);
	const float px = -fy, py = fx;
	const unsigned int color = GU_RGBA(255, 72, 48, 255);
	pspReserveDrawList(sizeof(UiVertex) * 3 + 64);
	UiVertex* vertices = static_cast<UiVertex*>(sceGuGetMemory(sizeof(UiVertex) * 3));
	vertices[0] = { color, x + fx * 9.0f, y + fy * 9.0f, 0.0f };
	vertices[1] = { color, x - fx * 5.0f + px * 5.0f, y - fy * 5.0f + py * 5.0f, 0.0f };
	vertices[2] = { color, x - fx * 5.0f - px * 5.0f, y - fy * 5.0f - py * 5.0f, 0.0f };
	sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 3, nullptr, vertices);
}

struct MapTextureVertex
{
	float u, v, x, y, z;
};

bool ensureWorldMapTexture()
{
	const MapDef& map = s_session.w.game.map;
	if (s_worldMapTexture.data)
		return true;
	if (s_worldMapTried || map.file.empty())
		return false;
	s_worldMapTried = true;
	const std::string path = s_dataRoot + "/" + map.file;
	if (!texImportFile(&s_worldMapTexture, path.c_str()))
	{
		pspLogf("world map texture unavailable: %s", path.c_str());
		return false;
	}
	return true;
}

bool ensureWorldMapDetail(size_t index)
{
	const MapDef& map = s_session.w.game.map;
	if (index >= map.tiles.size())
		return false;
	if (s_worldMapDetailTextures.size() != map.tiles.size())
	{
		s_worldMapDetailTextures.resize(map.tiles.size());
		s_worldMapDetailState.resize(map.tiles.size(), 0);
	}
	if (s_worldMapDetailState[index] != 0)
		return s_worldMapDetailState[index] == 1;
	const std::string path = s_dataRoot + "/" + map.tiles[index].file;
	if (!texImportFile(&s_worldMapDetailTextures[index], path.c_str()))
	{
		s_worldMapDetailState[index] = 2;
		pspLogf("world map detail unavailable: %s", path.c_str());
		return false;
	}
	s_worldMapDetailState[index] = 1;
	return true;
}

void pspFreeWorldMapTextures()
{
	if (s_worldMapTexture.data)
		deferredTexDelete(&s_worldMapTexture);
	s_worldMapTexture = PlatformTexture{};
	for (PlatformTexture& texture : s_worldMapDetailTextures)
		if (texture.data)
			deferredTexDelete(&texture);
	s_worldMapDetailTextures.clear();
	s_worldMapDetailState.clear();
	s_worldMapTried = false;
}

void drawMapTextureRect(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1)
{
	pspReserveDrawList(sizeof(MapTextureVertex) * 6 + 64);
	MapTextureVertex* v = static_cast<MapTextureVertex*>(sceGuGetMemory(sizeof(MapTextureVertex) * 6));
	const MapTextureVertex points[6] = {
		{ u0, v0, x0, y0, 0.0f }, { u1, v0, x1, y0, 0.0f }, { u0, v1, x0, y1, 0.0f },
		{ u1, v0, x1, y0, 0.0f }, { u1, v1, x1, y1, 0.0f }, { u0, v1, x0, y1, 0.0f }
	};
	std::copy(points, points + 6, v);
	sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 6, nullptr, v);
}

void bindMapTexture(const PlatformTexture& texture)
{
	sceGuTexMode(texture.format, 0, 0, texture.swizzled ? GU_TRUE : GU_FALSE);
	sceGuTexImage(0, texture.width, texture.height, texture.stride, texture.data);
	sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
	sceGuTexFilter(GU_LINEAR, GU_LINEAR);
	sceGuTexWrap(GU_CLAMP, GU_CLAMP);
}

void drawWorldMapLayer(const PlatformTexture& texture, float imageWidth, float imageHeight, float unitsPerPixel,
	float areaX, float areaY, float areaWidth, float areaHeight, float textureX, float textureY)
{
	if (!texture.data || !(unitsPerPixel > 0.0f) || !(areaWidth > 0.0f) || !(areaHeight > 0.0f))
		return;
	const float mapHeight = s_mapExtent * (272.0f / 480.0f);
	const float viewLeft = (s_mapCenterX - s_mapExtent * 0.5f - s_session.w.game.map.originX) / unitsPerPixel;
	const float viewRight = viewLeft + s_mapExtent / unitsPerPixel;
	const float viewTop = imageHeight - (s_mapCenterY + mapHeight * 0.5f - s_session.w.game.map.originY) / unitsPerPixel;
	const float viewBottom = viewTop + mapHeight / unitsPerPixel;
	const float x0 = std::max(viewLeft, std::max(0.0f, areaX));
	const float x1 = std::min(viewRight, std::min(imageWidth, areaX + areaWidth));
	const float y0 = std::max(viewTop, std::max(0.0f, areaY));
	const float y1 = std::min(viewBottom, std::min(imageHeight, areaY + areaHeight));
	if (x1 <= x0 || y1 <= y0)
		return;
	const float sx0 = 240.0f + (x0 - viewLeft) / (viewRight - viewLeft) * 480.0f;
	const float sx1 = 240.0f + (x1 - viewLeft) / (viewRight - viewLeft) * 480.0f;
	const float sy0 = (y0 - viewTop) / (viewBottom - viewTop) * 272.0f;
	const float sy1 = (y1 - viewTop) / (viewBottom - viewTop) * 272.0f;
	bindMapTexture(texture);
	drawMapTextureRect(sx0, sy0, sx1, sy1, textureX + x0 - areaX, textureY + y0 - areaY,
		textureX + x1 - areaX, textureY + y1 - areaY);
}

void drawPspWorldMap(World& world)
{
	if (!ensureWorldMapTexture())
	{
		uiText("WORLD MAP DATA UNAVAILABLE", 82.0f, 122.0f, GU_RGBA(232, 150, 100, 255));
		return;
	}
	const MapDef& map = world.game.map;
	if (map.width <= 0 || map.height <= 0 || !(map.unitsPerPixel > 0.0f))
		return;
	sceGuEnable(GU_TEXTURE_2D);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	drawWorldMapLayer(s_worldMapTexture, static_cast<float>(map.width), static_cast<float>(map.height),
		map.unitsPerPixel, 0.0f, 0.0f, static_cast<float>(map.width), static_cast<float>(map.height), 0.0f, 0.0f);
	if (map.detailUnitsPerPixel > 0.0f && s_mapExtent / 480.0f < map.unitsPerPixel)
		for (size_t i = 0; i < map.tiles.size(); ++i)
		{
			const MapTile& tile = map.tiles[i];
			if (!ensureWorldMapDetail(i))
				continue;
			drawWorldMapLayer(s_worldMapDetailTextures[i], static_cast<float>(map.detailWidth),
				static_cast<float>(map.detailHeight), map.detailUnitsPerPixel, static_cast<float>(tile.x),
				static_cast<float>(tile.y), static_cast<float>(tile.w), static_cast<float>(tile.h),
				static_cast<float>(tile.ox), static_cast<float>(tile.oy));
		}
	sceGuDisable(GU_TEXTURE_2D);
	const float mapHeight = s_mapExtent * (272.0f / 480.0f);
	// Unvisited exterior cells stay dimmed; this uses the same saved cell-discovery set as the inherited map.
	const int gx0 = static_cast<int>(std::floor(map.originX / 8192.0f));
	const int gy0 = static_cast<int>(std::floor(map.originY / 8192.0f));
	const int nx = static_cast<int>(std::ceil(map.width * map.unitsPerPixel / 8192.0f));
	const int ny = static_cast<int>(std::ceil(map.height * map.unitsPerPixel / 8192.0f));
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	for (int gy = gy0; gy < gy0 + ny; ++gy)
	{
		const float wy0 = gy * 8192.0f, wy1 = wy0 + 8192.0f;
		const float y0 = 136.0f - (wy1 - s_mapCenterY) / mapHeight * 272.0f;
		const float y1 = 136.0f - (wy0 - s_mapCenterY) / mapHeight * 272.0f;
		if (y1 < 0.0f || y0 > 272.0f)
			continue;
		for (int gx = gx0; gx < gx0 + nx; ++gx)
		{
			if (world.mapCellSeen(gx, gy))
				continue;
			const float wx0 = gx * 8192.0f, wx1 = wx0 + 8192.0f;
			const float x0 = 240.0f + (wx0 - s_mapCenterX) / s_mapExtent * 480.0f;
			const float x1 = 240.0f + (wx1 - s_mapCenterX) / s_mapExtent * 480.0f;
			if (x1 > 0.0f && x0 < 480.0f)
				uiRect(x0, y0, x1 - x0, y1 - y0, GU_RGBA(8, 7, 6, 225));
		}
	}
	sceGuDisable(GU_BLEND);
	if (world.current >= 0 && static_cast<size_t>(world.current) < world.cells.size()
		&& !world.cells[world.current].interior)
	{
		const float px = 240.0f + (world.player.feet[0] - s_mapCenterX) / s_mapExtent * 480.0f;
		const float py = 136.0f - (world.player.feet[1] - s_mapCenterY) / mapHeight * 272.0f;
		drawPspMapArrow(px, py, world.player.yaw);
	}
	const bool showNames = s_mapExtent < s_mapHomeExtent * 0.75f;
	for (const MapLabel& label : map.labels)
	{
		if (!world.mapKnown.count(lower(label.text)))
			continue;
		const float px = 240.0f + (label.x - s_mapCenterX) / s_mapExtent * 480.0f;
		const float py = 136.0f - (label.y - s_mapCenterY) / mapHeight * 272.0f;
		if (px < 3.0f || px >= 477.0f || py < 3.0f || py >= 269.0f)
			continue;
		uiRect(px - 3.0f, py - 3.0f, 6.0f, 6.0f, GU_RGBA(20, 16, 12, 255));
		uiRect(px - 2.0f, py - 2.0f, 4.0f, 4.0f, GU_RGBA(239, 211, 157, 255));
		if (showNames)
		{
			std::string title = label.text;
			for (char& ch : title)
			{
				const unsigned char c = static_cast<unsigned char>(ch);
				ch = std::isalnum(c) ? static_cast<char>(std::toupper(c)) : ' ';
			}
			uiText(title.c_str(), std::max(4.0f, std::min(470.0f - title.size() * 12.0f, px + 5.0f)), py + 4.0f,
				GU_RGBA(255, 242, 211, 255));
		}
	}
	// Tribunal custom map notes for the outdoors (an empty cell): the original's small red square markers.
	{
		int notesDrawn = 0;
		for (const World::MapNote& note : world.mapNotes)
		{
			if (!note.cell.empty())
				continue;
			const float sx = 240.0f + (note.x - s_mapCenterX) / s_mapExtent * 480.0f;
			const float sy = 136.0f - (note.y - s_mapCenterY) / mapHeight * 272.0f;
			if (sx < 4.0f || sx > 476.0f || sy < 4.0f || sy > 268.0f)
				continue;
			pspDrawMapNoteMarker(sx, sy, 9.0f);
			++notesDrawn;
		}
#if defined(MWPSP_PROFILE)
		static bool loggedWorldMapNotes;
		if (notesDrawn && !loggedWorldMapNotes)
		{
			logf("map: note markers %d", notesDrawn);
			loggedWorldMapNotes = true;
		}
#endif
	}
	{
		const float scale = 480.0f / s_mapExtent;
		PspDetectView view = { "world map", s_mapCenterX, s_mapCenterY, 240.0f, 136.0f, scale, scale,
			4.0f, 4.0f, 472.0f, 264.0f };
		pspDrawDetectedMarkers(world, view);
	}
}

void pspDrawMapZoomChrome()
{
	static PlatformTexture compass{};
	static bool compassTried = false, compassOk = false;
	if (pspLoadNamedUiTexture("compass", compass, compassTried, compassOk) && compass.data)
	{
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		UiPiece full = { 0, 0, compass.width, compass.height };
		pspDrawUiPiece(compass, full, 294.0f, 9.0f, 26.0f, 26.0f, 0xFFFFFFFFu);
		sceGuDisable(GU_BLEND);
#if defined(MWPSP_PROFILE)
		static bool loggedCompass;
		if (!loggedCompass)
		{
			logf("map: compass chrome compass %dx%d", compass.width, compass.height);
			loggedCompass = true;
		}
#endif
	}
	const float home = s_mapHomeExtent > 0.0f ? s_mapHomeExtent : 1.0f;
	const float extent = std::max(0.01f, s_mapExtent);
	const float factor = home / extent;
	const float fraction = std::max(0.0f, std::min(1.0f, (2.0f - extent / home) / (2.0f - 0.15f)));
	pspFrame("menu_thin_border", 334.0f, 8.0f, 136.0f, 26.0f);
	uiTextScaled("ZOOM", 342.0f, 17.0f, 0.52f, GU_RGBA(205, 184, 145, 255));
	char value[16];
	std::snprintf(value, sizeof(value), "%.1fX", factor);
	uiTextScaled(value, 466.0f - pspUiTextWidthScaled(value, 0.52f), 17.0f, 0.52f,
		GU_RGBA(255, 242, 211, 255));
	const float bx = 392.0f, by = 19.0f, bw = 44.0f;
	uiRect(bx, by, bw, 5.0f, GU_RGBA(12, 10, 8, 255));
	uiRect(bx + 1.0f, by + 1.0f, (bw - 2.0f) * fraction, 3.0f, GU_RGBA(185, 143, 78, 255));
	uiRect(bx + 1.0f + (bw - 4.0f) * fraction, by - 2.0f, 4.0f, 9.0f, GU_RGBA(255, 242, 211, 255));
}

void drawPspMap()
{
	World& world = s_session.w;
	if (s_mapGlobal)
	{
		sceGuDisable(GU_TEXTURE_2D);
		sceGuDisable(GU_DEPTH_TEST);
		sceGuDisable(GU_CULL_FACE);
		uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(17, 20, 22, 255));
		drawPspWorldMap(world);
		uiRect(0.0f, 0.0f, 480.0f, 42.0f, GU_RGBA(20, 16, 12, 225));
		uiRect(0.0f, 232.0f, 480.0f, 40.0f, GU_RGBA(20, 16, 12, 225));
		uiText("WORLD MAP", 34.0f, 15.0f, GU_RGBA(239, 211, 157, 255));
		pspDrawMapZoomChrome();
		uiText("DPAD PAN L/R ZOOM TRI CENTER", 34.0f, 236.0f, GU_RGBA(205, 184, 145, 255));
		uiText("SQUARE LOCAL MAP", 34.0f, 254.0f, GU_RGBA(205, 184, 145, 255));
		uiText("CIRCLE BACK", 390.0f, 254.0f, GU_RGBA(205, 184, 145, 255));
		pspFrame("menu_thick_border", 1.0f, 1.0f, 478.0f, 270.0f);
		sceGuEnable(GU_DEPTH_TEST);
		return;
	}
	const bool interior = world.current >= 0 && world.cells[world.current].interior;
	const float mapHeight = s_mapExtent * (272.0f / 480.0f);
	const float topZ = world.player.feet[2] + (interior ? 220.0f : 8000.0f);
	const float depth = interior ? 4000.0f : 16000.0f;
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(17, 20, 22, 255));
	sceGuEnable(GU_DEPTH_TEST);
	if (pspRenderLocalMap(world, s_mapCenterX, s_mapCenterY, s_mapExtent, topZ, depth) < 0)
		uiText("MAP GEOMETRY UNAVAILABLE", 62.0f, 112.0f, GU_RGBA(232, 150, 100, 255));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	const float px = 240.0f + (world.player.feet[0] - s_mapCenterX) / s_mapExtent * 480.0f;
	const float py = 136.0f - (world.player.feet[1] - s_mapCenterY) / mapHeight * 272.0f;
	if (interior)
	{
		float minXY[2], size = 0.0f;
		if (pspInteriorMapBounds(world.here(), minXY, size))
		{
			const std::string key = lower(world.cells[world.current].name);
			auto found = world.mapFog.find(key);
			if (found != world.mapFog.end())
				if (const PlatformTexture* fog = pspFogTexture(found->second, key))
				{
					// The same saved 32x32 grid as the HUD minimap, as one bilinear quad instead of 32x32 rectangles.
					const float fogX0 = 240.0f + (minXY[0] - s_mapCenterX) / s_mapExtent * 480.0f;
					const float fogX1 = 240.0f + (minXY[0] + size - s_mapCenterX) / s_mapExtent * 480.0f;
					const float fogY0 = 136.0f - (minXY[1] + size - s_mapCenterY) / mapHeight * 272.0f;
					const float fogY1 = 136.0f - (minXY[1] - s_mapCenterY) / mapHeight * 272.0f;
					pspDrawFogRect(*fog, fogX0, fogY0, fogX1, fogY1, 0, 0, 480, 272);
#if defined(MWPSP_PROFILE)
					static bool loggedMapFog;
					if (!loggedMapFog)
					{
						logf("map: fog %dx%d bilinear", World::kMapFog, World::kMapFog);
						loggedMapFog = true;
					}
#endif
				}
		}
	}
	drawPspMapArrow(px, py, world.player.yaw);
	// Tribunal custom map notes: the current interior's notes, or the outdoors' (empty cell) ones on the local exterior
	// map, at the same transform as the player's arrow.
	{
		const std::string cellKey = interior ? lower(world.cells[world.current].name) : std::string();
		int notesDrawn = 0;
		for (const World::MapNote& note : world.mapNotes)
		{
			if (note.cell != cellKey)
				continue;
			const float sx = 240.0f + (note.x - s_mapCenterX) / s_mapExtent * 480.0f;
			const float sy = 136.0f - (note.y - s_mapCenterY) / mapHeight * 272.0f;
			if (sx < 4.0f || sx > 476.0f || sy < 4.0f || sy > 268.0f)
				continue;
			pspDrawMapNoteMarker(sx, sy, 9.0f);
			++notesDrawn;
		}
#if defined(MWPSP_PROFILE)
		static bool loggedMapNotes;
		if (notesDrawn && !loggedMapNotes)
		{
			logf("map: note markers %d", notesDrawn);
			loggedMapNotes = true;
		}
#endif
	}
	{
		const float scale = 480.0f / s_mapExtent;
		PspDetectView view = { "local map", s_mapCenterX, s_mapCenterY, 240.0f, 136.0f, scale, scale,
			4.0f, 4.0f, 472.0f, 264.0f };
		pspDrawDetectedMarkers(world, view);
	}
	uiRect(0.0f, 0.0f, 480.0f, 42.0f, GU_RGBA(20, 16, 12, 225));
	uiRect(0.0f, 232.0f, 480.0f, 40.0f, GU_RGBA(20, 16, 12, 225));
	uiText(interior ? "LOCAL INTERIOR MAP" : "LOCAL EXTERIOR MAP", 34.0f, 15.0f,
		GU_RGBA(239, 211, 157, 255));
	pspDrawMapZoomChrome();
	uiText("DPAD PAN L/R ZOOM TRI CENTER", 34.0f, 236.0f, GU_RGBA(205, 184, 145, 255));
	uiText(world.game.map.file.empty() ? "CIRCLE BACK" : "SQUARE WORLD MAP", 34.0f, 254.0f,
		GU_RGBA(205, 184, 145, 255));
	if (!world.game.map.file.empty())
		uiText("CIRCLE BACK", 390.0f, 254.0f, GU_RGBA(205, 184, 145, 255));
	pspFrame("menu_thick_border", 1.0f, 1.0f, 478.0f, 270.0f);
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspRest()
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	const World& world = s_session.w;
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
	uiRect(44.0f, 22.0f, 392.0f, 228.0f, GU_RGBA(37, 30, 22, 255));
	pspFrame("menu_thick_border", 44.0f, 22.0f, 392.0f, 228.0f);
	uiText(s_session.restSleep ? "REST" : "WAIT", 66.0f, 42.0f, GU_RGBA(239, 211, 157, 255));
	const float values[] = { world.stats.health, world.stats.magicka, world.stats.fatigue };
	const float maxima[] = { world.stats.healthMax, world.stats.magickaMax, world.stats.fatigueMax };
	const unsigned int colors[] = { static_cast<unsigned int>(GU_RGBA(202,48,36,255)),
		static_cast<unsigned int>(GU_RGBA(64,106,224,255)), static_cast<unsigned int>(GU_RGBA(54,176,82,255)) };
	const char* names[] = { "HEALTH", "MAGICKA", "FATIGUE" };
	for (int i = 0; i < 3; ++i)
	{
		const float y = 74.0f + i * 22.0f;
		uiText(names[i], 66.0f, y, GU_RGBA(205,184,145,255));
		uiRect(176.0f, y, 208.0f, 12.0f, GU_RGBA(12,10,8,255));
		const float fraction = maxima[i] > 0.0f ? std::max(0.0f, std::min(1.0f, values[i] / maxima[i])) : 0.0f;
		uiRect(178.0f, y + 2.0f, 204.0f * fraction, 8.0f, colors[i]);
	}
	if (s_session.restDone >= 0)
	{
		char progress[48];
		std::snprintf(progress, sizeof(progress), "%s %d / %d HOURS", s_session.restSleep ? "RESTING" : "WAITING", s_session.restDone, s_session.restTotal);
		uiText(progress, 68.0f, 157.0f, GU_RGBA(255,242,211,255));
		uiRect(68.0f, 177.0f, 344.0f, 9.0f, GU_RGBA(12,10,8,255));
		const float fraction = s_session.restTotal > 0 ? std::min(1.0f, static_cast<float>(s_session.restDone) / s_session.restTotal) : 1.0f;
		uiRect(70.0f, 179.0f, 340.0f * fraction, 5.0f, GU_RGBA(185,143,78,255));
		uiText("CIRCLE STOP", 68.0f, 221.0f, GU_RGBA(205,184,145,255));
	}
	else
	{
		char hours[40];
		std::snprintf(hours, sizeof(hours), "%d HOURS", s_session.restHours);
		uiText(hours, 70.0f, 157.0f, GU_RGBA(255,242,211,255));
		if (s_session.restSleep)
		{
			uiText(s_restFocus == 0 ? "> UNTIL HEALED" : "  UNTIL HEALED", 70.0f, 185.0f,
				s_restFocus == 0 ? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
			uiText(s_restFocus == 1 ? "> REST" : "  REST", 70.0f, 205.0f,
				s_restFocus == 1 ? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
			uiText(s_restFocus == 2 ? "> CANCEL" : "  CANCEL", 260.0f, 205.0f,
				s_restFocus == 2 ? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
		}
		else
		{
			uiText(s_restFocus == 0 ? "> WAIT" : "  WAIT", 70.0f, 195.0f,
				s_restFocus == 0 ? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
			uiText(s_restFocus == 1 ? "> CANCEL" : "  CANCEL", 260.0f, 195.0f,
				s_restFocus == 1 ? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
		}
		uiText("LEFT/RIGHT HOURS   CROSS CHOOSE   CIRCLE BACK", 68.0f, 226.0f, GU_RGBA(205,184,145,255));
	}
	sceGuEnable(GU_DEPTH_TEST);
}

void pspDrawClassArt(const Session& session, const std::string& classId, float x, float y, float w, float h);

void drawPspLevelUp()
{
#if defined(MWPSP_PROFILE)
	static bool loggedLevelUp;
	if (!loggedLevelUp)
	{
		logf("levelup: draw class %s", s_session.w.stats.cls.c_str());
		loggedLevelUp = true;
	}
#endif
	static const char* const names[] = { "STRENGTH", "INTELLIGENCE", "WILLPOWER", "AGILITY", "SPEED", "ENDURANCE", "PERSONALITY", "LUCK" };
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18,15,12,255));
	// The original level-up window's class picture, dimmed behind the attribute picker.
	pspDrawClassArt(s_session, s_session.w.stats.cls, 48.0f, 20.0f, 384.0f, 192.0f);
	// (blended: without GU_BLEND the alpha is ignored and the picture would be covered outright)
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	uiRect(48.0f, 20.0f, 384.0f, 232.0f, GU_RGBA(18,15,12,190));
	sceGuDisable(GU_BLEND);
	pspFrame("menu_thick_border", 48.0f, 20.0f, 384.0f, 232.0f);
	uiTextScaled("LEVEL UP", 68.0f, 36.0f, 0.8f, GU_RGBA(239,211,157,255));
	const int nextLevel = s_session.w.stats.level + 1;
	char levelLabel[32];
	std::snprintf(levelLabel, sizeof(levelLabel), "LEVEL %d", nextLevel);
	uiTextScaled(levelLabel, 416.0f - pspUiTextWidthScaled(levelLabel, 0.8f), 36.0f, 0.8f,
		GU_RGBA(239,211,157,255));
	for (int i = 0; i < 8; ++i)
	{
		const float x = 68.0f + (i / 4) * 178.0f, y = 70.0f + (i % 4) * 30.0f;
		const bool selected = std::find(s_session.levelPicks.begin(), s_session.levelPicks.end(), i) != s_session.levelPicks.end();
		const bool can = s_session.w.stats.attributes[i] < 100;
		if (i == s_session.levelCursor)
			pspFocusRect(x - 4.0f, y - 3.0f, 168.0f, 24.0f);
		else if (selected)
			uiRect(x - 4.0f, y - 3.0f, 168.0f, 24.0f, GU_RGBA(54,43,29,235));
		pspFrame("menu_button_frame", x - 4.0f, y - 3.0f, 168.0f, 24.0f);
		if (i == s_session.levelCursor)
			pspFrame("menu_thin_border", x - 2.0f, y - 1.0f, 164.0f, 20.0f);
		char label[48];
		std::snprintf(label, sizeof(label), "%c %s %d", selected ? '+' : ' ', names[i],
			s_session.w.stats.attributes[i]);
		uiTextScaled(label, x, y, 0.68f, !can ? GU_RGBA(110,100,82,255)
			: selected ? GU_RGBA(255,242,211,255) : GU_RGBA(230,215,187,255));
		const int mult = s_session.attrMultiplier(i);
		if (mult > 1 && can)
		{
			char xmult[16];
			std::snprintf(xmult, sizeof(xmult), "x%d", mult);
			uiTextScaled(xmult, x + 150.0f, y, 0.68f, GU_RGBA(239,211,157,255));
		}
	}
	pspFrame("menu_button_frame", 183.0f, 201.0f, 112.0f, 24.0f);
	if (s_session.levelCursor == 8)
		uiRect(186.0f, 204.0f, 106.0f, 18.0f, GU_RGBA(77,59,34,235));
	uiTextScaled("OK", 226.0f, 205.0f, 0.8f, GU_RGBA(255,242,211,255));
	uiHintScaled("CROSS CHOOSE   UP/DOWN MOVE   LEFT/RIGHT COLUMN", 68.0f, 234.0f, 0.55f,
		GU_RGBA(205,184,145,255));
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspQuickKeyOverview(const World& world)
{
	if (!s_quickKeyOverview || s_session.screen != SCR_NONE)
		return;
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(84.0f, 64.0f, 312.0f, 150.0f, GU_RGBA(18, 15, 12, 242));
	pspFrame("menu_thick_border", 84.0f, 64.0f, 312.0f, 150.0f);
	uiTextScaled("QUICK KEYS", 102.0f, 76.0f, 0.72f, GU_RGBA(239, 211, 157, 255));
	static const char* const dirs[4] = { "UP", "RIGHT", "DOWN", "LEFT" };
	for (int k = 0; k < 4; ++k)
	{
		const float y = 102.0f + k * 24.0f;
		if (k == 0)
			uiRect(100.0f, y - 3.0f, 280.0f, 22.0f, GU_RGBA(38, 31, 22, 220));
		uiTextScaled(dirs[k], 106.0f, y, 0.62f, GU_RGBA(205, 184, 145, 255));
		const std::string& q = world.stats.quickKeys[k];
		std::string name;
		if (!q.empty())
		{
			const bool isSpell = q.compare(0, 6, "magic:") == 0 && q.compare(0, 11, "magic:item:") != 0;
			const std::string id = q.compare(0, 4, "inv:") == 0 ? q.substr(4)
				: q.compare(0, 11, "magic:item:") == 0 ? q.substr(11)
				: q.compare(0, 6, "magic:") == 0 ? q.substr(6) : q;
			if (isSpell)
			{
				auto it = world.game.spells.find(id);
				name = it != world.game.spells.end() ? it->second.name : id;
			}
			else if (const Object* object = world.game.object(id))
				name = object->name.str();
			else
				name = id;
			if (name.size() > 28)
				name.resize(27), name += '.';
		}
		uiTextScaled(name.empty() ? "(EMPTY)" : name.c_str(), 170.0f, y, 0.62f,
			name.empty() ? GU_RGBA(120, 108, 88, 255) : GU_RGBA(255, 242, 211, 255));
	}
	uiHintScaled("SELECT + DPAD ASSIGN   RELEASE TO CLOSE", 102.0f, 193.0f, 0.48f, GU_RGBA(170, 154, 128, 255));
#if defined(MWPSP_PROFILE)
	static bool loggedQuickOverview;
	if (!loggedQuickOverview)
	{
		logf("hud: quick key overview shown");
		loggedQuickOverview = true;
	}
#endif
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspNameEntry()
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
	// (the panel holds the hint line too: it used to sit 2 px below the panel's bottom edge, outside the frame)
	uiRect(52.0f, 14.0f, 376.0f, 250.0f, GU_RGBA(37, 30, 22, 255));
	uiRect(52.0f, 14.0f, 376.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	const char* prompt = s_session.wantText == Session::TEXT_SEARCH ? "JOURNAL SEARCH" : "WHAT IS YOUR NAME";
	uiText(prompt, 78.0f, 28.0f, GU_RGBA(239, 211, 157, 255));
	uiRect(78.0f, 50.0f, 324.0f, 22.0f, GU_RGBA(12, 10, 8, 255));
	const std::string shownName = s_nameBuffer.empty() ? "_" : s_nameBuffer;
	uiText(shownName.c_str(), 86.0f, 54.0f, GU_RGBA(255, 242, 211, 255));
	const unsigned int labelColor = GU_RGBA(205, 184, 145, 255);
	const unsigned int selectedColor = GU_RGBA(255, 242, 211, 255);
	// (the twenty-six letters in six columns; space, delete and done as their own wide buttons beneath them, with the
	// hint row of 16 px badges kept inside the panel's bottom edge)
	for (int i = 0; i < 29; ++i)
	{
		if (i < 26)
		{
			const int row = i / 6, column = i % 6;
			const float x = 78.0f + column * 53.0f;
			const float y = 82.0f + row * 26.0f;
			if (i == s_nameCursor)
				pspFocusRect(x, y, 49.0f, 22.0f);
			else
				uiRect(x, y, 49.0f, 22.0f, GU_RGBA(26, 22, 17, 255));
			const char label[2] = { static_cast<char>('A' + i), 0 };
			// (raw: the badge parser turns the letters L and R into controller badges)
			uiTextRaw(label, x + 19.0f, y + 3.0f, i == s_nameCursor ? selectedColor : labelColor);
			continue;
		}
		const float x = 78.0f + (i - 26) * 110.0f;
		const float y = 214.0f;
		if (i == s_nameCursor)
			pspFocusRect(x, y, 104.0f, 22.0f);
		else
			uiRect(x, y, 104.0f, 22.0f, GU_RGBA(26, 22, 17, 255));
		const char* label = i == 26 ? "SPACE" : i == 27 ? "DELETE" : "DONE";
		const float lw = pspUiTextWidth(label);
		uiTextRaw(label, x + (104.0f - lw) * 0.5f, y + 3.0f,
			i == s_nameCursor ? selectedColor : labelColor);
	}
	uiText("CROSS CHOOSE   START DONE", 78.0f, 240.0f, labelColor);
	sceGuEnable(GU_DEPTH_TEST);
}

void moveNameCursor(int dx, int dy)
{
	// (the function buttons form one more row, three wide, under the letters)
	if (s_nameCursor >= 26)
	{
		if (dx)
			s_nameCursor = 26 + (s_nameCursor - 26 + dx + 3) % 3;
		if (dy < 0)
			s_nameCursor = 24 + std::min(s_nameCursor - 26, 1);
		return;
	}
	int row = s_nameCursor / 6, column = s_nameCursor % 6;
	// (the last letter row holds two letters, not six)
	const int width = row == 4 ? 2 : 6;
	if (dx)
		column = (column + dx + width) % width;
	if (dy > 0)
	{
		if (row == 4)
		{
			s_nameCursor = 26 + std::min(column, 2);
			return;
		}
		row = (row + 1) % 5;
		column = std::min(column, row == 4 ? 1 : 5);
	}
	else if (dy < 0)
	{
		row = (row + 4) % 5;
		column = std::min(column, row == 4 ? 1 : 5);
	}
	s_nameCursor = row * 6 + column;
}

bool pspChargenScreen(Screen screen)
{
	return screen == SCR_RACE || screen == SCR_CLASS_METHOD || screen == SCR_CLASS_LIST
		|| screen == SCR_CLASS_QUIZ || screen == SCR_CLASS_RESULT
		|| screen == SCR_CLASS_CREATE || screen == SCR_BIRTH || screen == SCR_REVIEW;
}

bool pspScreenImplemented(Screen screen)
{
	switch (screen)
	{
	case SCR_NONE: case SCR_DIALOGUE: case SCR_BOOK: case SCR_CONTAINER: case SCR_INVENTORY:
	case SCR_JOURNAL: case SCR_STATS: case SCR_RACE: case SCR_CLASS_METHOD: case SCR_CLASS_LIST:
	case SCR_CLASS_QUIZ: case SCR_CLASS_RESULT: case SCR_BIRTH: case SCR_REVIEW: case SCR_REST:
	case SCR_END: case SCR_BARTER: case SCR_DEATH: case SCR_TRAVEL: case SCR_MAP: case SCR_MAGIC:
	case SCR_SPELLS: case SCR_ARREST: case SCR_TRAINING: case SCR_REPAIR: case SCR_GAMEMENU:
	case SCR_LEVELUP: case SCR_PERSUADE: case SCR_ALCHEMY: case SCR_SPELLMAKE: case SCR_ENCHANT:
	case SCR_RECHARGE: case SCR_OPTIONS: case SCR_AUDIO: case SCR_LOOK: case SCR_CLASS_CREATE:
		return true;
	default:
		return false;
	}
}

const char* pspScreenName(Screen screen)
{
	switch (screen)
	{
	case SCR_SAVES: return "SAVE LIST";
	case SCR_CONTROLS: return "CONTROLS";
	case SCR_DISPLAY: return "DISPLAY";
	case SCR_LOOK: return "LOOK SETTINGS";
	case SCR_CONSOLE: return "CONSOLE";
	case SCR_AUDIO: return "AUDIO";
	default: return "UNKNOWN";
	}
}

void drawPspUnsupportedScreen(Screen screen)
{
	uiRect(48.0f, 62.0f, 384.0f, 148.0f, GU_RGBA(18, 15, 12, 242));
	uiRect(48.0f, 62.0f, 384.0f, 2.0f, GU_RGBA(190, 149, 83, 255));
	uiText("SCREEN NOT AVAILABLE", 76.0f, 84.0f, GU_RGBA(239, 211, 157, 255));
	uiText(pspScreenName(screen), 76.0f, 111.0f, GU_RGBA(220, 207, 183, 255));
	uiText("SCREEN IS NOT IMPLEMENTED", 76.0f, 143.0f, GU_RGBA(205, 184, 145, 255));
	uiText("CIRCLE RETURN TO GAME MENU", 76.0f, 183.0f, GU_RGBA(205, 184, 145, 255));
}

std::vector<std::string> pspChargenRows(const Session& session)
{
	std::vector<std::string> rows;
	switch (session.screen)
	{
	case SCR_RACE:
		for (const RaceDef& race : session.w.game.races)
			if (race.playable)
				rows.push_back(race.name);
		break;
	case SCR_CLASS_METHOD:
		rows.push_back("ANSWER HIS QUESTIONS");
		rows.push_back("PICK FROM CLASS LIST");
		rows.push_back("CREATE A CUSTOM CLASS");
		break;
	case SCR_CLASS_QUIZ:
		if (session.quizIndex >= 0 && session.quizIndex < static_cast<int>(session.w.game.quiz.size()))
			for (const std::string& answer : session.w.game.quiz[session.quizIndex].answers)
				rows.push_back(answer);
		break;
	case SCR_CLASS_RESULT:
		rows.push_back("BACK TO METHOD");
		rows.push_back("ACCEPT CLASS");
		break;
	case SCR_CLASS_LIST:
		for (const ClassDef& cls : session.w.game.classes)
			if (cls.playable)
				rows.push_back(cls.name);
		break;
	case SCR_BIRTH:
		for (const BirthDef& sign : session.w.game.birthsigns)
			rows.push_back(sign.name);
		break;
	case SCR_REVIEW:
		rows.push_back("CONFIRM CHARACTER");
		break;
	default:
		break;
	}
	return rows;
}

const char* pspChargenTitle(const Session& session)
{
	switch (session.screen)
	{
	case SCR_RACE: return "CHOOSE RACE";
	case SCR_CLASS_METHOD: return "CHOOSE CLASS METHOD";
	case SCR_CLASS_LIST: return "CHOOSE CLASS";
	case SCR_CLASS_QUIZ: return "CLASS QUESTION";
	case SCR_CLASS_RESULT: return "YOUR CLASS";
	case SCR_CLASS_CREATE: return "CREATE YOUR CLASS";
	case SCR_BIRTH: return "CHOOSE BIRTHSIGN";
	case SCR_REVIEW: return "REVIEW CHARACTER";
	default: return "CHARACTER CREATION";
	}
}

void resetChargenFocus(Session& session)
{
	if (s_chargenScreen == session.screen)
		return;
	s_chargenScreen = session.screen;
	s_chargenFocus = 0;
	const std::vector<std::string> rows = pspChargenRows(session);
	if (session.screen == SCR_RACE)
	{
		s_raceMode = 0;
		for (size_t i = 0, at = 0; i < session.w.game.races.size(); ++i)
			if (session.w.game.races[i].playable)
			{
				if (lower(session.w.game.races[i].id) == lower(session.w.stats.race) && at < rows.size())
					s_chargenFocus = static_cast<int>(at);
				++at;
			}
		// (a fresh character has no head/hair chosen: the preview and the Face/Hair counts show the first of each, as
		// PlayerBody::rebuild picks them)
		for (int hair = 0; hair < 2; ++hair)
		{
			const auto* choices = playerHeadChoices(session.w, hair != 0);
			std::string& chosen = hair ? session.w.stats.hair : session.w.stats.head;
			if (choices && !choices->empty() && chosen.empty())
				chosen = (*choices)[0].first.str();
		}
	}
	else if (session.screen == SCR_CLASS_LIST)
	{
		for (size_t i = 0, at = 0; i < session.w.game.classes.size(); ++i)
			if (session.w.game.classes[i].playable)
			{
				if (session.w.game.classes[i].id == session.w.stats.cls && at < rows.size())
					s_chargenFocus = static_cast<int>(at);
				++at;
			}
	}
	else if (session.screen == SCR_BIRTH)
	{
		for (size_t i = 0; i < session.w.game.birthsigns.size(); ++i)
			if (session.w.game.birthsigns[i].id == session.w.stats.birthsign)
				s_chargenFocus = static_cast<int>(i);
	}
}

// The birthsign constellation (tools/convert/artassets.py: art/birthsign/<id>.ptx), as OpenMW's chargen_birth layout
// shows it in the image box beside the list.
void pspDrawChargenArt(const Session& session, int index, float x, float y, float w, float h)
{
	if (index < 0 || index >= static_cast<int>(session.w.game.birthsigns.size()))
		return;
	const BirthDef& sign = session.w.game.birthsigns[index];
	if (s_chargenArtId != sign.id)
	{
		if (s_chargenArtOk || s_chargenArt.data)
			deferredTexDelete(&s_chargenArt);
		s_chargenArt = PlatformTexture{};
		s_chargenArtOk = false;
		s_chargenArtId = sign.id;
		auto art = session.w.game.art.birthsign.find(lower(sign.id));
		if (art != session.w.game.art.birthsign.end() && art->second.h > 0)
			s_chargenArtOk = texImportFile(&s_chargenArt,
				(s_dataRoot + "/" + art->second.file).c_str());
#if defined(MWPSP_PROFILE)
		if (s_chargenArtOk)
			logf("chargen: birthsign art %s %dx%d", sign.id.c_str(), s_chargenArt.width, s_chargenArt.height);
#endif
	}
	if (!s_chargenArtOk || !s_chargenArt.data)
		return;
	UiPiece full = { 0, 0, s_chargenArt.width, s_chargenArt.height };
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	pspDrawUiPiece(s_chargenArt, full, x, y, w, h, 0xFFFFFFFFu);
	sceGuDisable(GU_BLEND);
}

// The class picture (the same textures/levelup art the original's class and level-up windows show).
void pspDrawClassArt(const Session& session, const std::string& classId, float x, float y, float w, float h)
{
	if (classId.empty())
		return;
	const std::string key = lower(classId);
	if (s_classArtId != key)
	{
		if (s_classArtOk || s_classArt.data)
			deferredTexDelete(&s_classArt);
		s_classArt = PlatformTexture{};
		s_classArtOk = false;
		s_classArtId = key;
		auto art = session.w.game.art.levelup.find(key);
		if (art != session.w.game.art.levelup.end() && art->second.h > 0)
			s_classArtOk = texImportFile(&s_classArt, (s_dataRoot + "/" + art->second.file).c_str());
#if defined(MWPSP_PROFILE)
		if (s_classArtOk)
			logf("chargen: class art %s %dx%d", key.c_str(), s_classArt.width, s_classArt.height);
#endif
	}
	if (!s_classArtOk || !s_classArt.data)
		return;
	UiPiece full = { 0, 0, s_classArt.width, s_classArt.height };
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	pspDrawUiPiece(s_classArt, full, x, y, w, h, 0xFFFFFFFFu);
	sceGuDisable(GU_BLEND);
}

// Word-wrap plain text to a column width (words, not mid-word cuts) at a character budget per line.
// Word wrap measured against the font's real advances at `scale` (the Magic Cards glyphs are proportional: an uppercase
// letter is about 11 px at 1.0, a lowercase one about 7.7, so a fixed character count ran lines past their panels).
// Words longer than one line are split. A truncated block ends with "..." on its last line.
std::vector<std::string> pspWrapWidth(const std::string& text, float maxWidth, float scale, int maxLines)
{
	std::vector<std::string> lines;
	std::string line;
	bool truncated = false;
	for (size_t i = 0; i < text.size();)
	{
		while (i < text.size() && (text[i] == ' ' || text[i] == '\n')) ++i;
		if (i >= text.size()) break;
		size_t end = i;
		while (end < text.size() && text[end] != ' ' && text[end] != '\n') ++end;
		std::string word = text.substr(i, end - i);
		i = end;
		if (!line.empty() && pspUiTextWidthScaled((line + " " + word).c_str(), scale) > maxWidth)
		{
			if (static_cast<int>(lines.size()) + 1 >= maxLines) { truncated = true; break; }
			lines.push_back(line);
			line.clear();
		}
		if (line.empty() && pspUiTextWidthScaled(word.c_str(), scale) > maxWidth)
		{
			// a single over-long word: hard split at the width
			std::string rest = word;
			while (pspUiTextWidthScaled(rest.c_str(), scale) > maxWidth && rest.size() > 1)
			{
				size_t cut = rest.size() - 1;
				while (cut > 1 && pspUiTextWidthScaled(rest.substr(0, cut).c_str(), scale) > maxWidth) --cut;
				if (static_cast<int>(lines.size()) + 1 >= maxLines) { truncated = true; break; }
				lines.push_back(rest.substr(0, cut));
				rest.erase(0, cut);
			}
			line = rest;
			continue;
		}
		if (!line.empty()) line.push_back(' ');
		line += word;
	}
	if (!line.empty())
	{
		if (static_cast<int>(lines.size()) + 1 > maxLines) truncated = true;
		else lines.push_back(line);
	}
	else if (!lines.empty() && lines.size() >= static_cast<size_t>(maxLines) && !truncated)
		truncated = true;
	if (truncated && !lines.empty())
	{
		std::string& last = lines.back();
		while (!last.empty() && pspUiTextWidthScaled((last + "...").c_str(), scale) > maxWidth) last.pop_back();
		if (last.empty()) last = "...";
		else last += "...";
	}
	return lines;
}

// The race screen, as the 3DS's (mwrender/race.cpp): the race list on the left, the race's description, skill bonuses
// and attributes on the right, with Face / Hair / Sex chosen live (the face preview is the body behind the panels).
// The old multi-screen wizard listed the head and hair ids (b_n_redguard_m_head_01 ...) and its CONTINUE row ran out
// of the list panel.
void drawPspRace(Session& session)
{
	const std::vector<std::string> rows = pspChargenRows(session);
	const int count = static_cast<int>(rows.size());
	if (s_chargenFocus >= count)
		s_chargenFocus = count > 0 ? count - 1 : 0;
	const unsigned int titleColor = GU_RGBA(239, 211, 157, 255);
	const unsigned int labelColor = GU_RGBA(205, 184, 145, 255);
	const unsigned int selectedColor = GU_RGBA(255, 242, 211, 255);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	// The 3D face preview (the body behind the panels, at the screen's centre) shows through a framed window between
	// the two panels: the world around the window is dimmed, the window itself is left clear (no panel over it).
	const float listW = 150.0f, previewX = 165.0f, previewW = 150.0f, previewY = 6.0f, previewH = 216.0f;
	const float detailX = 319.0f, detailW = 157.0f;
	uiRect(0.0f, 0.0f, previewX, 272.0f, GU_RGBA(10, 8, 6, 90));
	uiRect(previewX + previewW, 0.0f, 480.0f - previewX - previewW, 272.0f, GU_RGBA(10, 8, 6, 90));
	uiRect(previewX, 0.0f, previewW, previewY, GU_RGBA(10, 8, 6, 90));
	uiRect(previewX, previewY + previewH, previewW, 272.0f - previewY - previewH, GU_RGBA(10, 8, 6, 90));
	// the preview window's gold frame (the 3D behind it stays undimmed)
	{
		const unsigned int gold = GU_RGBA(185, 143, 78, 255);
		uiRect(previewX, previewY, previewW, 2.0f, gold);
		uiRect(previewX, previewY + previewH - 2.0f, previewW, 2.0f, gold);
		uiRect(previewX, previewY, 2.0f, previewH, gold);
		uiRect(previewX + previewW - 2.0f, previewY, 2.0f, previewH, gold);
	}
	// left: the race list
	uiRect(4.0f, 6.0f, listW, 260.0f, GU_RGBA(37, 30, 22, 238));
	uiRect(4.0f, 6.0f, listW, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("CHOOSE RACE", 12.0f, 14.0f, titleColor);
	const int visibleRows = 8;
	const int first = std::max(0, std::min(s_chargenFocus - visibleRows / 2, std::max(0, count - visibleRows)));
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuScissor(6, 34, static_cast<int>(listW) - 4, 178);
	for (int i = first; i < count && i < first + visibleRows; ++i)
	{
		const float y = 42.0f + (i - first) * 22.0f;
		if (i == s_chargenFocus)
			pspFocusRect(10.0f, y - 3.0f, listW - 12.0f, 19.0f);
		uiText(rows[i].c_str(), 14.0f, y, i == s_chargenFocus ? selectedColor : labelColor);
	}
	sceGuScissor(0, 0, 480, 272);
	sceGuDisable(GU_SCISSOR_TEST);
	uiText("UP/DOWN RACE", 9.0f, 224.0f, labelColor);
	uiText("CROSS OK", 12.0f, 244.0f, labelColor);
	// under the preview: how to turn the face
	uiHintScaled("NUB TURN FACE", previewX + 6.0f, previewY + previewH + 12.0f, 0.72f, labelColor);
	// right: the selected race's details and the appearance rows
	uiRect(detailX, 6.0f, detailW, 260.0f, GU_RGBA(37, 30, 22, 238));
	uiRect(detailX, 6.0f, detailW, 2.0f, GU_RGBA(185, 143, 78, 255));
	const RaceDef* chosen = nullptr;
	for (const RaceDef& race : session.w.game.races)
		if (race.playable && count > 0 && race.name == rows[s_chargenFocus])
		{
			chosen = &race;
			break;
		}
	const bool female = session.w.stats.female;
	const float dx = detailX + 5.0f, dw = detailW - 10.0f;
	if (chosen)
	{
		// Details fit the narrow right panel (dx..dx+dw): name, up to five description lines (an ellipsis marks a cut),
		// the race's skill bonuses (two columns of up to five) and the eight attributes in four rows. The Magic Cards
		// font's glyph box is 15 px at scale 1, so a line needs 16 x scale.
		sceGuEnable(GU_SCISSOR_TEST);
		sceGuScissor(static_cast<int>(detailX) + 1, 8, static_cast<int>(detailW) - 2, 160);
		uiTextScaled(chosen->name.c_str(), dx, 10.0f, 0.8f, titleColor);
		float y = 24.0f;
		std::vector<std::string> descLines = pspWrapWidth(chosen->desc, dw, 0.54f, 5);
		for (const std::string& line : descLines)
		{
			uiTextScaled(line.c_str(), dx, y, 0.54f, GU_RGBA(220, 207, 183, 255));
			y += 8.0f;
		}
		uiTextScaled("SKILL BONUSES", dx, 67.0f, 0.62f, titleColor);
		const int bonusColumns = 2, maxBonusRows = 5;
		const int bonusCount = static_cast<int>(chosen->skillBonus.size());
		const int maxShown = bonusColumns * maxBonusRows;
		for (int i = 0; i < bonusCount && i < maxShown; ++i)
		{
			const int col = i / maxBonusRows, row = i % maxBonusRows;
			std::string line;
			if (i == maxShown - 1 && bonusCount > maxShown)
				line = "+" + std::to_string(bonusCount - (maxShown - 1)) + " more";
			else
				line = skillName(session.w, chosen->skillBonus[i].first) + " +"
					+ std::to_string(chosen->skillBonus[i].second);
			uiTextScaled(line.c_str(), dx + col * (dw * 0.5f), 77.0f + row * 8.0f, 0.52f, labelColor);
		}
		uiTextScaled("ATTRIBUTES", dx, 120.0f, 0.62f, titleColor);
		for (int row = 0; row < 4; ++row)
		{
			std::string line;
			for (int i = row * 2; i < row * 2 + 2; ++i)
			{
				if (!line.empty()) line += "  ";
				line += attrName(session.w, i) + " " + std::to_string(chosen->attributes[i][female ? 1 : 0]);
			}
			uiTextScaled(line.c_str(), dx, 130.0f + row * 8.0f, 0.54f, labelColor);
		}
		sceGuScissor(0, 0, 480, 272);
		sceGuDisable(GU_SCISSOR_TEST);
	}
	// appearance: Face and Hair are counts (like the 3DS's "Face i / n"), not the head ids
	const std::string headNow = session.w.stats.head;
	const std::string hairNow = session.w.stats.hair;
	int headCount = 0, headIndex = 0, hairCount = 0, hairIndex = 0;
	if (const auto* choices = playerHeadChoices(session.w, false))
	{
		headCount = static_cast<int>(choices->size());
		for (int k = 0; k < headCount; ++k)
			if ((*choices)[k].first.str() == headNow)
			{
				headIndex = k;
				break;
			}
	}
	if (const auto* choices = playerHeadChoices(session.w, true))
	{
		hairCount = static_cast<int>(choices->size());
		for (int k = 0; k < hairCount; ++k)
			if ((*choices)[k].first.str() == hairNow)
			{
				hairIndex = k;
				break;
			}
	}
	char faceHair[64];
	std::snprintf(faceHair, sizeof(faceHair), "FACE %d / %d   HAIR %d / %d",
		headCount ? headIndex + 1 : 0, headCount, hairCount ? hairIndex + 1 : 0, hairCount);
	uiTextScaled(faceHair, dx, 170.0f, 0.68f, selectedColor);
	uiTextScaled(female ? "SEX  FEMALE" : "SEX  MALE", dx, 184.0f, 0.68f, selectedColor);
	uiHintScaled("LEFT/RIGHT FACE", dx, 202.0f, 0.62f, labelColor);
	uiHintScaled("L/R HAIR", dx, 213.5f, 0.62f, labelColor);
	uiHintScaled("SQUARE/TRIANGLE SEX", dx, 225.0f, 0.62f, labelColor);
	uiHintScaled("CROSS OK", dx, 236.5f, 0.62f, labelColor);
	sceGuDisable(GU_BLEND);
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspChargen(Session& session)
{
	if (session.screen == SCR_RACE)
	{
		resetChargenFocus(session);
		drawPspRace(session);
		return;
	}
	resetChargenFocus(session);
	const std::vector<std::string> rows = pspChargenRows(session);
	const bool racePreview = session.screen == SCR_RACE;
	const bool birthPreview = session.screen == SCR_BIRTH;
	const bool classPreview = session.screen == SCR_CLASS_LIST;
	const bool twoColumn = birthPreview || classPreview;
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	if (racePreview)
	{
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(10, 8, 6, 70));
		uiRect(14.0f, 24.0f, 194.0f, 224.0f, GU_RGBA(37, 30, 22, 238));
		uiRect(14.0f, 24.0f, 194.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	}
	else if (twoColumn)
	{
		// The list and the selected sign/class picture share one window, so neither the rows nor the image goes past
		// the frame (both used to sit a little outside the generic 388-wide panel).
		uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
		uiRect(24.0f, 18.0f, 432.0f, 240.0f, GU_RGBA(37, 30, 22, 255));
		uiRect(24.0f, 18.0f, 432.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	}
	else
	{
		uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
		uiRect(46.0f, 24.0f, 388.0f, 224.0f, GU_RGBA(37, 30, 22, 255));
		uiRect(46.0f, 24.0f, 388.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	}
	const char* title = pspChargenTitle(session);
	if (racePreview && s_raceMode == 3) title = "CONTINUE";
	uiText(title, racePreview ? 28.0f : twoColumn ? 42.0f : 70.0f, 43.0f, GU_RGBA(239, 211, 157, 255));
	if (session.screen == SCR_RACE)
		uiText(session.w.stats.female ? "FEMALE" : "MALE", 28.0f, 58.0f, GU_RGBA(205, 184, 145, 255));
	const int visibleRows = racePreview ? 5 : twoColumn ? 9 : 6;
	const int first = std::max(0, s_chargenFocus - visibleRows / 2);
	const int last = std::min(static_cast<int>(rows.size()), first + visibleRows);
	for (int i = first; i < last; ++i)
	{
		const bool quiz = session.screen == SCR_CLASS_QUIZ;
		const float y = (quiz ? 114.0f : racePreview ? 76.0f : twoColumn ? 68.0f : 78.0f)
			+ (i - first) * (quiz ? 40.0f : twoColumn ? 18.0f : 25.0f);
		if (i == s_chargenFocus)
			pspFocusRect(racePreview ? 24.0f : twoColumn ? 32.0f : 66.0f, y - 3.0f,
				racePreview ? 174.0f : twoColumn ? 182.0f : 348.0f, quiz ? 27.0f : 22.0f);
		const unsigned int rowColor = i == s_chargenFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255);
		if (quiz)
		{
			const std::vector<std::string> lines = pspWrapWidth(rows[i], 350.0f, 1.0f, 2);
			for (size_t line = 0; line < lines.size(); ++line)
				uiText(lines[line].c_str(), 78.0f, y + line * 12.0f, rowColor);
		}
		else
			uiText(rows[i].c_str(), racePreview ? 32.0f : twoColumn ? 40.0f : 78.0f, y, rowColor);
	}
	if (birthPreview && !session.w.game.birthsigns.empty())
	{
		// The constellation above the sign's description and gifts, as the original birthsign menu's image box.
		const float panelX = 224.0f, artW = 220.0f, artH = artW * 133.0f / 259.0f;
		uiRect(panelX, 58.0f, 228.0f, 190.0f, GU_RGBA(26, 22, 17, 255));
		pspFrame("menu_thin_border", panelX, 58.0f, 228.0f, 190.0f);
		pspDrawChargenArt(session, s_chargenFocus, panelX + 3.0f, 61.0f, artW, artH);
		const BirthDef& sign = session.w.game.birthsigns[
			std::max(0, std::min(s_chargenFocus, static_cast<int>(session.w.game.birthsigns.size()) - 1))];
		std::string desc;
		for (char c : sign.desc)
			desc.push_back(c == '\n' ? ' ' : c);
		// Wrap at word ends (the description is one long line in the data), three lines of the panel.
		std::vector<std::string> descLines = pspWrapWidth(desc, 216.0f, 1.0f, 3);
		for (size_t line = 0; line < descLines.size() && line < 3; ++line)
			uiText(descLines[line].c_str(), panelX + 6.0f, 61.0f + artH + 4.0f + line * 12.0f,
				GU_RGBA(205, 184, 145, 255));
		std::string gifts;
		for (const std::string& id : sign.spells)
		{
			auto spell = session.w.game.spells.find(lower(id));
			if (spell == session.w.game.spells.end())
				continue;
			const std::string& name = spell->second.name;
			if (gifts.size() + name.size() + 2 > 54)
				break;
			if (!gifts.empty())
				gifts += ", ";
			gifts += name;
		}
		if (!gifts.empty())
			uiText(("GIFTS " + gifts.substr(0, 48)).c_str(), panelX + 6.0f, 61.0f + artH + 42.0f,
				GU_RGBA(239, 211, 157, 255));
	}
	if (classPreview)
	{
		const ClassDef* chosen = nullptr;
		for (size_t i = 0, at = 0; i < session.w.game.classes.size(); ++i)
			if (session.w.game.classes[i].playable)
			{
				if (static_cast<int>(at) == s_chargenFocus)
				{
					chosen = &session.w.game.classes[i];
					break;
				}
				++at;
			}
		if (chosen)
		{
			const float panelX = 224.0f, artW = 220.0f, artH = artW * 0.5f;
			uiRect(panelX, 58.0f, 228.0f, 190.0f, GU_RGBA(26, 22, 17, 255));
			pspFrame("menu_thin_border", panelX, 58.0f, 228.0f, 190.0f);
			pspDrawClassArt(session, chosen->id, panelX + 3.0f, 61.0f, artW, artH);
			std::vector<std::string> descLines = pspWrapWidth(chosen->desc, 216.0f, 1.0f, 4);
			for (size_t line = 0; line < descLines.size() && line < 4; ++line)
				uiText(descLines[line].c_str(), panelX + 6.0f, 61.0f + artH + 4.0f + line * 12.0f,
					GU_RGBA(205, 184, 145, 255));
		}
	}
	if (session.screen == SCR_CLASS_QUIZ && session.quizIndex >= 0
		&& session.quizIndex < static_cast<int>(session.w.game.quiz.size()))
	{
		char questionNumber[24];
		snprintf(questionNumber, sizeof(questionNumber), "QUESTION %d", session.quizIndex + 1);
		uiText(questionNumber, 70.0f, 58.0f, GU_RGBA(205, 184, 145, 255));
		const std::vector<std::string> lines = pspWrapWidth(session.w.game.quiz[session.quizIndex].question,
			356.0f, 1.0f, 3);
		for (size_t line = 0; line < lines.size(); ++line)
			uiText(lines[line].c_str(), 70.0f, 74.0f + line * 12.0f, GU_RGBA(239, 211, 157, 255));
	}
	if (session.screen == SCR_CLASS_RESULT)
	{
		uiText(session.pickedClass.c_str(), 78.0f, 68.0f, GU_RGBA(239, 211, 157, 255));
		uiText("BASED ON YOUR ANSWERS", 78.0f, 91.0f, GU_RGBA(205, 184, 145, 255));
	}
	if (session.screen == SCR_REVIEW)
	{
		// (below the Confirm row: it used to sit at y 92, inside the row's highlight, and read as a second row)
		uiText(session.w.stats.name.c_str(), 78.0f, 108.0f, GU_RGBA(239, 211, 157, 255));
		uiText("CHECK YOUR NAME THEN CONFIRM", 78.0f, 128.0f, GU_RGBA(205, 184, 145, 255));
	}
	uiText("CROSS CHOOSE", twoColumn ? 40.0f : 78.0f, 229.0f, GU_RGBA(205, 184, 145, 255));
	if (racePreview)
		sceGuDisable(GU_BLEND);
	sceGuEnable(GU_DEPTH_TEST);
}

enum { PSP_CF_NAME, PSP_CF_SPEC, PSP_CF_ATTR0, PSP_CF_ATTR1, PSP_CF_MAJOR0,
	PSP_CF_MINOR0 = PSP_CF_MAJOR0 + 5, PSP_CF_DESC = PSP_CF_MINOR0 + 5, PSP_CF_BACK, PSP_CF_OK };

void ensurePspClassDraft(Session& session)
{
	if (session.classDraftReady)
		return;
	ClassDef draft{};
	draft.id = kCustomClassId;
	draft.name = session.w.game.gmstLabel("scustomclassname", "Adventurer");
	draft.specialization = 0;
	draft.attributes[0] = ATTR_STRENGTH;
	draft.attributes[1] = ATTR_AGILITY;
	for (int i = 0; i < 5; ++i)
	{
		draft.major[i] = i;
		draft.minor[i] = 5 + i;
	}
	draft.playable = true;
	session.classDraft = session.w.stats.customClass.id.empty() ? draft : session.w.stats.customClass;
	session.classDraftReady = true;
	s_classField = PSP_CF_NAME;
	s_classPicking = -1;
	s_classTextTarget = -1;
}

int& pspClassSkill(ClassDef& draft, int field)
{
	return field < PSP_CF_MINOR0 ? draft.major[field - PSP_CF_MAJOR0] : draft.minor[field - PSP_CF_MINOR0];
}

int pspClassChoiceCount(int field)
{
	if (field == PSP_CF_SPEC) return 3;
	if (field == PSP_CF_ATTR0 || field == PSP_CF_ATTR1) return 8;
	return 27;
}

std::string pspClassChoiceLabel(const World& world, int field, int choice)
{
	if (field == PSP_CF_SPEC) return specName(world, choice);
	if (field == PSP_CF_ATTR0 || field == PSP_CF_ATTR1) return attrName(world, choice);
	return skillName(world, choice);
}

int pspClassCurrentChoice(const ClassDef& draft, int field)
{
	if (field == PSP_CF_SPEC) return draft.specialization;
	if (field == PSP_CF_ATTR0 || field == PSP_CF_ATTR1) return draft.attributes[field - PSP_CF_ATTR0];
	return field < PSP_CF_MINOR0 ? draft.major[field - PSP_CF_MAJOR0] : draft.minor[field - PSP_CF_MINOR0];
}

void choosePspClassOption(Session& session)
{
	ClassDef& draft = session.classDraft;
	const int selected = s_classOption;
	if (s_classPicking == PSP_CF_SPEC)
		draft.specialization = selected;
	else if (s_classPicking == PSP_CF_ATTR0 || s_classPicking == PSP_CF_ATTR1)
	{
		int& mine = draft.attributes[s_classPicking - PSP_CF_ATTR0];
		int& other = draft.attributes[PSP_CF_ATTR1 - s_classPicking];
		if (other == selected) other = mine;
		mine = selected;
	}
	else
	{
		int& mine = pspClassSkill(draft, s_classPicking);
		for (int field = PSP_CF_MAJOR0; field < PSP_CF_DESC; ++field)
			if (field != s_classPicking && pspClassSkill(draft, field) == selected)
			{
				pspClassSkill(draft, field) = mine;
				break;
			}
		mine = selected;
	}
	s_classPicking = -1;
}

void commitPspClassText(Session& session)
{
	if (s_classTextTarget == PSP_CF_NAME)
		session.classDraft.name = s_classTextBuffer.empty()
			? session.w.game.gmstLabel("scustomclassname", "Adventurer") : s_classTextBuffer;
	else if (s_classTextTarget == PSP_CF_DESC)
		session.classDraft.desc = s_classTextBuffer;
	s_classTextTarget = -1;
}

void drawPspClassCreate(Session& session)
{
	ensurePspClassDraft(session);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18,15,12,255));
	uiRect(18.0f, 12.0f, 444.0f, 248.0f, GU_RGBA(37,30,22,255));
	uiRect(18.0f, 20.0f, 444.0f, 2.0f, GU_RGBA(185,143,78,255));
	uiText("CREATE YOUR CLASS", 34.0f, 31.0f, GU_RGBA(239,211,157,255));
	if (s_classTextTarget >= 0)
	{
		const char* title = s_classTextTarget == PSP_CF_NAME ? "CLASS NAME" : "CLASS DESCRIPTION";
		uiText(title, 44.0f, 57.0f, GU_RGBA(239,211,157,255));
		uiRect(44.0f, 73.0f, 392.0f, 22.0f, GU_RGBA(12,10,8,255));
		std::string shown = s_classTextBuffer;
		if (shown.size() > 32) shown = shown.substr(shown.size() - 32);
		if (shown.empty()) shown = "_";
		uiText(shown.c_str(), 50.0f, 78.0f, GU_RGBA(255,242,211,255));
		// 26 letters in 6 columns of 60 px cells; the last row's SPACE / DELETE / DONE keys are wider than a letter
		// cell (6 uppercase letters are ~66 px in this font, which ran DELETE into the DONE key), so they span the
		// remaining columns with room for their labels.
		for (int i = 0; i < 29; ++i)
		{
			float x = 44.0f, y = 105.0f, w = 60.0f;
			if (i < 24)
			{
				x = 44.0f + (i % 6) * 65.0f;
				y = 105.0f + (i / 6) * 23.0f;
			}
			else if (i < 26)
			{
				x = 44.0f + (i % 6) * 65.0f;
				y = 105.0f + 4 * 23.0f;
			}
			else
			{
				y = 105.0f + 4 * 23.0f;
				if (i == 26) { x = 179.0f; w = 78.0f; }
				else if (i == 27) { x = 262.0f; w = 90.0f; }
				else { x = 357.0f; w = 72.0f; }
			}
			if (i == s_classKeyboardCursor)
				pspFocusRect(x, y, w, 20.0f);
			else
				uiRect(x, y, w, 20.0f, GU_RGBA(26, 22, 17, 255));
			char label[8] = {};
			if (i < 26) label[0] = static_cast<char>('A' + i);
			else if (i == 26) std::strcpy(label, "SPACE");
			else if (i == 27) std::strcpy(label, "DELETE");
			else std::strcpy(label, "DONE");
			const float labelW = pspUiTextWidth(label);
			uiText(label, x + std::max(4.0f, (w - labelW) * 0.5f), y + 4.0f, GU_RGBA(255,242,211,255));
		}
		uiText("CROSS TYPE   CIRCLE DELETE   SQUARE CANCEL   START DONE", 44.0f, 225.0f, GU_RGBA(205,184,145,255));
	}
	else if (s_classPicking >= 0)
	{
		const int count = pspClassChoiceCount(s_classPicking);
		const int first = std::max(0, std::min(s_classOption - 4, count - 8));
		uiText("CHOOSE", 40.0f, 56.0f, GU_RGBA(239,211,157,255));
		for (int i = first; i < std::min(count, first + 8); ++i)
		{
			const float y = 76.0f + (i - first) * 18.5f;
			if (i == s_classOption)
				pspFocusRect(40.0f, y - 2.0f, 400.0f, 17.0f);
			const bool attribute = s_classPicking == PSP_CF_ATTR0 || s_classPicking == PSP_CF_ATTR1;
			const bool skill = s_classPicking >= PSP_CF_MAJOR0 && s_classPicking < PSP_CF_DESC;
			if (attribute)
				pspDrawStatIcon(i, pspAttributeIconKey(i), 48.0f, y - 1.0f, 14.0f);
			else if (skill)
				pspDrawStatIcon(8 + i, pspSkillIconKey(i), 48.0f, y - 1.0f, 14.0f);
			std::string label = pspClassChoiceLabel(session.w, s_classPicking, i);
			if (i == pspClassCurrentChoice(session.classDraft, s_classPicking)) label += " *";
			uiTextScaled(label.c_str(), attribute || skill ? 68.0f : 48.0f, y, 0.66f,
				GU_RGBA(255,242,211,255));
		}
		uiHintScaled("CROSS CHOOSE   CIRCLE BACK", 40.0f, 228.0f, 0.55f, GU_RGBA(205,184,145,255));
	}
	else
	{
		ClassDef& c = session.classDraft;
		const char* labels[] = { "NAME", "SPECIALIZATION", "FAVORED ATTRIBUTE 1", "FAVORED ATTRIBUTE 2",
			"MAJOR 1", "MAJOR 2", "MAJOR 3", "MAJOR 4", "MAJOR 5",
			"MINOR 1", "MINOR 2", "MINOR 3", "MINOR 4", "MINOR 5", "DESCRIPTION", "BACK", "ACCEPT" };
		for (int field = 0; field <= PSP_CF_OK; ++field)
		{
			float x = 46.0f, y = 52.0f;
			if (field <= PSP_CF_ATTR1)
				y = 52.0f + field * 17.0f;
			if (field >= PSP_CF_MAJOR0 && field < PSP_CF_MINOR0)
				x = 46.0f, y = 120.0f + (field - PSP_CF_MAJOR0) * 18.0f;
			else if (field >= PSP_CF_MINOR0 && field < PSP_CF_DESC)
				x = 258.0f, y = 120.0f + (field - PSP_CF_MINOR0) * 18.0f;
			else if (field == PSP_CF_DESC)
				y = 215.0f;
			else if (field == PSP_CF_BACK)
				x = 276.0f, y = 215.0f;
			else if (field == PSP_CF_OK)
				x = 372.0f, y = 215.0f;
			const bool attributeField = field == PSP_CF_ATTR0 || field == PSP_CF_ATTR1;
			const bool skillField = field >= PSP_CF_MAJOR0 && field < PSP_CF_DESC;
			if (attributeField)
			{
				const int attr = c.attributes[field - PSP_CF_ATTR0];
				pspDrawStatIcon(attr, pspAttributeIconKey(attr), x - 16.0f, y - 1.0f, 14.0f);
			}
			else if (skillField)
			{
				const int skill = pspClassCurrentChoice(c, field);
				pspDrawStatIcon(8 + skill, pspSkillIconKey(skill), x - 16.0f, y - 1.0f, 14.0f);
			}
			if (field == s_classField)
				pspFocusRect(x - 5.0f, y - 2.0f, field == PSP_CF_DESC ? 210.0f : field >= PSP_CF_BACK ? 86.0f : 202.0f, 14.0f);
			std::string value;
			if (field == PSP_CF_NAME) value = c.name;
			else if (field == PSP_CF_SPEC) value = specName(session.w, c.specialization);
			else if (field == PSP_CF_ATTR0 || field == PSP_CF_ATTR1) value = attrName(session.w, c.attributes[field - PSP_CF_ATTR0]);
			else if (field >= PSP_CF_MAJOR0 && field < PSP_CF_DESC) value = skillName(session.w, pspClassCurrentChoice(c, field));
			else if (field == PSP_CF_DESC) value = c.desc.empty() ? "(none)" : c.desc;
			else if (field == PSP_CF_BACK) value = "";
			else if (field == PSP_CF_OK) value = "";
			std::string line = field >= PSP_CF_BACK ? labels[field] : std::string(labels[field]) + ": " + value;
			if (line.size() > 38) line.resize(38);
			uiTextScaled(line.c_str(), x, y, 0.6f, field == s_classField
				? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
		}
		uiHintScaled("UP/DOWN MOVE   CROSS EDIT   CIRCLE BACK", 38.0f, 239.0f, 0.55f,
			GU_RGBA(205,184,145,255));
	}
	sceGuEnable(GU_DEPTH_TEST);
}

bool pspHasPersuadeService(Session& session);
bool pspHasBarterService(Session& session);
bool pspHasTravelService(const Session& session);
bool pspHasSpellService(const Session& session);
bool pspHasSpellmakingService(const Session& session);
bool pspHasTrainingService(const Session& session);
bool pspHasRepairService(const Session& session);
bool pspHasEnchantmentService(const Session& session);
bool pspHasShareService(Session& session);

std::vector<std::string> pspDialogueRows(Session& session)
{
	if (!session.dlg.choices.empty())
	{
		std::vector<std::string> rows;
		for (const auto& choice : session.dlg.choices)
			rows.push_back(choice.first);
		return rows;
	}
	if (session.dlg.goodbye)
		return {};
	std::vector<std::string> rows;
	if (pspHasPersuadeService(session))
		rows.push_back(session.w.game.gmst("spersuasion", "Persuasion"));
	if (pspHasBarterService(session))
		rows.push_back(session.w.game.gmst("sbarter", "Barter"));
	if (pspHasTravelService(session))
		rows.push_back(session.w.game.gmst("stravel", "Travel"));
	if (pspHasSpellService(session))
		rows.push_back(session.w.game.gmst("sspells", "Spells"));
	if (pspHasSpellmakingService(session))
		rows.push_back(session.w.game.gmst("sspellmakingmenutitle", "Spellmaking"));
	if (pspHasEnchantmentService(session))
		rows.push_back(session.w.game.gmst("senchanting", "Enchanting"));
	if (pspHasTrainingService(session))
		rows.push_back(session.w.game.gmst("strain", "Training"));
	if (pspHasRepairService(session))
		rows.push_back(session.w.game.gmst("srepair", "Repair"));
	if (pspHasShareService(session))
		rows.push_back(session.w.game.gmst("scompanionshare", "Share"));
	rows.insert(rows.end(), session.dlg.topics.begin(), session.dlg.topics.end());
	return rows;
}

bool pspCanOfferService(const Session& session)
{
	return session.dlg.open && !session.dlg.goodbye && session.dlg.choices.empty()
		&& session.dlg.ref >= 0 && session.dlg.ref < static_cast<int>(session.w.refs.size());
}

bool pspHasPersuadeService(Session& session)
{
	return pspCanOfferService(session) && session.w.refs[session.dlg.ref].recType == REC_NPC_;
}

bool pspHasTravelService(const Session& session)
{
	if (!pspCanOfferService(session))
		return false;
	const int actor = session.w.refs[session.dlg.ref].actor;
	return actor >= 0 && actor < static_cast<int>(session.w.game.actors.size())
		&& !session.w.game.actors[actor].travel.empty();
}

bool pspHasTrainingService(const Session& session)
{
	if (!pspCanOfferService(session))
		return false;
	const int actor = session.w.refs[session.dlg.ref].actor;
	return actor >= 0 && actor < static_cast<int>(session.w.game.actors.size())
		&& (session.w.game.actors[actor].services & 0x4000);
}

bool pspHasRepairService(const Session& session)
{
	if (!pspCanOfferService(session))
		return false;
	const int actor = session.w.refs[session.dlg.ref].actor;
	return actor >= 0 && actor < static_cast<int>(session.w.game.actors.size())
		&& (session.w.game.actors[actor].services & 0x20000);
}

bool pspHasEnchantmentService(const Session& session)
{
	if (!pspCanOfferService(session))
		return false;
	const int actor = session.w.refs[session.dlg.ref].actor;
	return actor >= 0 && actor < static_cast<int>(session.w.game.actors.size())
		&& (session.w.game.actors[actor].services & 0x10000);
}

bool pspHasSpellmakingService(const Session& session)
{
	if (!pspCanOfferService(session))
		return false;
	const int actor = session.w.refs[session.dlg.ref].actor;
	return actor >= 0 && actor < static_cast<int>(session.w.game.actors.size())
		&& (session.w.game.actors[actor].services & 0x8000);
}

bool pspHasSpellService(const Session& session)
{
	if (!pspCanOfferService(session))
		return false;
	const int actor = session.w.refs[session.dlg.ref].actor;
	return actor >= 0 && actor < static_cast<int>(session.w.game.actors.size())
		&& (session.w.game.actors[actor].services & 0x800);
}

bool pspHasBarterService(Session& session)
{
	return pspCanOfferService(session) && session.isMerchant(session.dlg.ref);
}

bool pspHasShareService(Session& session)
{
	return pspCanOfferService(session) && session.isCompanion(session.dlg.ref);
}

int pspDialogueServiceCount(Session& session)
{
	return static_cast<int>(pspHasPersuadeService(session)) + static_cast<int>(pspHasBarterService(session))
		+ static_cast<int>(pspHasTravelService(session))
		+ static_cast<int>(pspHasSpellService(session))
		+ static_cast<int>(pspHasSpellmakingService(session))
		+ static_cast<int>(pspHasEnchantmentService(session))
		+ static_cast<int>(pspHasTrainingService(session))
		+ static_cast<int>(pspHasRepairService(session))
		+ static_cast<int>(pspHasShareService(session));
}

std::vector<std::string> pspSpellsForSale(Session& session)
{
	const int ref = session.barterRef;
	const int actor = ref >= 0 && ref < static_cast<int>(session.w.refs.size()) ? session.w.refs[ref].actor : -1;
	if (actor < 0 || actor >= static_cast<int>(session.w.game.actors.size()))
		return {};
	const ActorDef& merchant = session.w.game.actors[actor];
	const std::vector<std::string> known = session.knownSpells();
	const RaceDef* race = session.w.game.raceOf(merchant.race.c_str());
	std::vector<std::string> spells;
	for (const Atom& atom : merchant.spells)
	{
		const std::string id = atom.str();
		auto found = session.w.game.spells.find(id);
		if (found == session.w.game.spells.end() || found->second.type != 0)
			continue;
		if (race && std::any_of(race->spells.begin(), race->spells.end(), [&](const std::string& racial) {
			return lower(racial) == lower(id);
		}))
			continue;
		if (std::find(known.begin(), known.end(), id) != known.end())
			continue;
		spells.push_back(id);
	}
	return spells;
}

bool pspInteriorMapBounds(const Cell& cell, float minXY[2], float& size)
{
	float lo[2] = { 1.0e9f, 1.0e9f }, hi[2] = { -1.0e9f, -1.0e9f };
	for (const CellBatch& batch : cell.batches)
		for (int axis = 0; axis < 2; ++axis)
		{
			lo[axis] = std::min(lo[axis], batch.bmin[axis]);
			hi[axis] = std::max(hi[axis], batch.bmax[axis]);
		}
	if (lo[0] > hi[0] || lo[1] > hi[1])
		return false;
	size = std::max(hi[0] - lo[0], hi[1] - lo[1]) * 1.04f + 64.0f;
	minXY[0] = (lo[0] + hi[0] - size) * 0.5f;
	minXY[1] = (lo[1] + hi[1] - size) * 0.5f;
	return true;
}

std::vector<std::string> pspMagicChoices(Session& session)
{
	std::vector<std::string> choices = session.knownSpells();
	for (const InventoryItem& item : session.w.inventory)
		if (const SpellDef* enchantment = session.w.enchantmentOf(item))
			if ((enchantment->type == ENCH_USE || enchantment->type == ENCH_ONCE)
				&& session.w.game.object(item.id))
			{
				const std::string id = "item:" + item.id;
				if (std::find(choices.begin(), choices.end(), id) == choices.end())
					choices.push_back(id);
			}
	return choices;
}

struct PspBarterItem
{
	int from = -1;
	int index = -1;
	int count = 0;
	int price = 0;
	int dealt = 0;
	std::string id;
	bool equipped = false;
};

std::vector<PspBarterItem> pspBarterItems(Session& session)
{
	std::vector<PspBarterItem> items;
	const int ref = session.barterRef;
	if (ref < 0 || ref >= static_cast<int>(session.w.refs.size()))
		return items;
	if (session.barterSell)
	{
		for (size_t i = 0; i < session.w.inventory.size(); ++i)
		{
			const InventoryItem& inventory = session.w.inventory[i];
			if (!session.merchantTrades(ref, session.w.game.object(inventory.id)))
				continue;
			PspBarterItem item;
			item.from = -1;
			item.index = static_cast<int>(i);
			item.count = inventory.count;
			item.price = session.barterPrice(ref, session.w.itemValue(inventory.id, inventory.soul), false);
			item.id = inventory.id;
			item.equipped = inventory.equipped;
			for (const Session::BarterLine& line : session.barterDeal)
				if (line.sell && line.from == item.from && line.index == item.index)
					item.dealt = line.count;
			items.push_back(std::move(item));
		}
	}
	else
	{
		for (const auto& good : session.merchantGoods(ref))
		{
			const ContentItem stack = session.merchantGood(good);
			if (!session.merchantTrades(ref, session.w.game.object(stack.second)))
				continue;
			PspBarterItem item;
			item.from = good.first;
			item.index = good.second;
			item.count = stockCount(stack.first);
			item.price = session.barterPrice(ref, session.w.itemValue(stack.second, stack.soul), true);
			item.id = stack.second;
			for (const Session::BarterLine& line : session.barterDeal)
				if (!line.sell && line.from == item.from && line.index == item.index)
					item.dealt = line.count;
			items.push_back(std::move(item));
		}
	}
	return items;
}

// A list scrollbar using the original vertical scroll track/thumb art when the list is longer than its window.
void pspDrawListScrollbar(float x, float y, float h, int first, int visible, int total, float width = 7.0f)
{
	if (visible <= 0 || total <= visible || h <= 0.0f)
		return;
	static PlatformTexture track{}, thumb{};
	static bool trackTried = false, trackOk = false, thumbTried = false, thumbOk = false;
	first = std::max(0, std::min(first, total - visible));
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	if (pspLoadNamedUiTexture("menu_scroll_bar_vert", track, trackTried, trackOk))
	{
		UiPiece full = { 0, 0, track.width, track.height };
		pspDrawUiPiece(track, full, x, y, width, h, 0xFFFFFFFFu);
	}
	else
		uiRect(x, y, 3.0f, h, GU_RGBA(77, 59, 34, 255));
	const float frac = static_cast<float>(visible) / static_cast<float>(total);
	const float thumbH = std::max(14.0f, h * frac);
	const float thumbY = y + (h - thumbH) * (static_cast<float>(first) / std::max(1, total - visible));
	if (pspLoadNamedUiTexture("menu_scroll_button_vert", thumb, thumbTried, thumbOk))
	{
		UiPiece full = { 0, 0, thumb.width, thumb.height };
		pspDrawUiPiece(thumb, full, x, thumbY, width, thumbH, 0xFFFFFFFFu);
	}
	else
		uiRect(x, thumbY, 3.0f, thumbH, GU_RGBA(239, 211, 157, 255));
	sceGuDisable(GU_BLEND);
}

void drawPspBarter(Session& session)
{
	if (session.barterRef < 0 || session.barterRef >= static_cast<int>(session.w.refs.size()))
		return;
	const std::vector<PspBarterItem> items = pspBarterItems(session);
	const bool counting = session.barterCounting;
	s_barterFocus = items.empty() ? 0 : std::max(0, std::min(s_barterFocus, static_cast<int>(items.size()) - 1));
	s_barterScroll = std::max(0, std::min(s_barterScroll, std::max(0, static_cast<int>(items.size()) - 8)));
	const int ref = session.barterRef;
	const int actor = ref >= 0 && ref < static_cast<int>(session.w.refs.size()) ? session.w.refs[ref].actor : -1;
	const std::string merchant = actor >= 0 && actor < static_cast<int>(session.w.game.actors.size())
		? session.w.game.actors[actor].name.str() : "BARTER";
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	pspDialogPanel();
	uiText(merchant.c_str(), 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	uiText(session.barterSell ? "SELL  (L/R BUY)" : "BUY  (L/R SELL)", 46.0f, 52.0f,
		GU_RGBA(255, 242, 211, 255));
	char purse[48];
	snprintf(purse, sizeof(purse), "THEIRS %d  YOU %d", session.w.refs[ref].gold, session.w.itemCount("gold_001"));
	uiText(purse, 255.0f, 35.0f, GU_RGBA(205, 184, 145, 255));
	if (items.empty())
		uiText(session.barterSell ? "NOTHING THEY WOULD BUY" : "NOTHING FOR SALE", 48.0f, 76.0f,
			GU_RGBA(205, 184, 145, 255));
	for (int i = s_barterScroll; i < static_cast<int>(items.size()) && i < s_barterScroll + 8; ++i)
	{
		const PspBarterItem& item = items[i];
		const int y = 68 + (i - s_barterScroll) * 17;
		if (i == s_barterFocus)
			pspFocusRect(40.0f, y - 2.0f, 400.0f, 16.0f);
		const Object* object = session.w.game.object(item.id);
		std::string label = object ? object->name.str() : item.id;
		label += " x" + std::to_string(std::max(0, item.count - item.dealt));
		if (item.dealt > 0)
			label += " [DEAL " + std::to_string(item.dealt) + "]";
		if (label.size() > 39)
			label.resize(39);
		const bool icon = object && object->iconIx >= 0 && pspDrawItemIcon(object->iconIx, 44.0f, y - 1.0f, 14.0f);
		uiText(label.c_str(), icon ? 62.0f : 48.0f, y, i == s_barterFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		const std::string price = std::to_string(item.price) + "G";
		uiText(price.c_str(), 394.0f, y, GU_RGBA(205, 184, 145, 255));
	}
	pspDrawListScrollbar(430.0f, 66.0f, 136.0f, s_barterScroll, 8, static_cast<int>(items.size()));
	const int balance = session.barterBalance();
	const int total = session.barterHaggled(std::abs(balance));
	const std::string amount = balance < 0 ? "YOU PAY " + std::to_string(total) + "G"
		: "YOU RECEIVE " + std::to_string(total) + "G";
	uiText(amount.c_str(), 46.0f, 211.0f, GU_RGBA(239, 211, 157, 255));
	if (counting)
	{
		const std::string quantity = "COUNT " + std::to_string(session.barterCount) + "  CROSS SET";
		uiText(quantity.c_str(), 250.0f, 211.0f, GU_RGBA(255, 242, 211, 255));
		uiText("LEFT/RIGHT +/-1  L/R +/-10  CIRCLE CANCEL", 46.0f, 238.0f,
			GU_RGBA(205, 184, 145, 255));
	}
	else
	{
		uiText("CROSS ADD/EDIT  LEFT/RIGHT HAGGLE", 46.0f, 224.0f, GU_RGBA(205, 184, 145, 255));
		uiText("TRIANGLE OFFER  SQUARE CLEAR  CIRCLE DONE", 46.0f, 242.0f,
			GU_RGBA(205, 184, 145, 255));
	}
	sceGuEnable(GU_DEPTH_TEST);
}

std::vector<std::string> pspDialogueTextLines(const Session& session)
{
	// Words are not cut: the original page wraps at a space, so "Move along." never becomes "M / ove along.".
	std::vector<std::string> lines;
	const size_t wrap = 40;
	for (const DialogueEntry& entry : session.dlg.history)
	{
		if (!entry.header.empty())
			lines.push_back(entry.header);
		std::string line;
		for (char c : entry.text)
		{
			if (c == '\n')
			{
				lines.push_back(line);
				line.clear();
				continue;
			}
			line.push_back(c);
			if (line.size() < wrap)
				continue;
			size_t space = line.find_last_of(' ');
			if (space == std::string::npos || space < wrap / 3)
				space = line.size();
			lines.push_back(line.substr(0, space));
			line.erase(0, std::min(line.size(), space + 1));
		}
		if (!line.empty())
			lines.push_back(line);
	}
	return lines;
}

void pspLoadBookArt(Session& session, bool scroll);

void drawPspDialogue(Session& session)
{
	const std::vector<std::string> textLines = pspDialogueTextLines(session);
	if (s_dialogueRevision != session.dlg.revision)
	{
		s_dialogueRevision = session.dlg.revision;
		s_dialogueFocus = 0;
		s_dialogueScroll = std::max(0, static_cast<int>(textLines.size()) - kPspDialogueTextRows);
	}
	const std::vector<std::string> rows = pspDialogueRows(session);
	if (s_dialogueFocus >= static_cast<int>(rows.size()))
		s_dialogueFocus = rows.empty() ? 0 : static_cast<int>(rows.size()) - 1;
	s_dialogueScroll = std::max(0, std::min(s_dialogueScroll,
		std::max(0, static_cast<int>(textLines.size()) - kPspDialogueTextRows)));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	// openmw_dialogue_window.layout: a framed window whose left column is the history page (MW_Box + MW_BookPage) with
	// its scrollbar, and whose right column is the disposition bar, the topic list and the Goodbye button. The 588x433
	// window maps onto the 480x272 screen: left column 318 wide, right column 136, the original margins.
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(26, 22, 18, 248));
	pspFrame("menu_thick_border", 1.0f, 1.0f, 478.0f, 270.0f);
	bool npc = false;
	if (session.dlg.ref >= 0 && session.dlg.ref < static_cast<int>(session.w.refs.size()))
	{
		const Ref& speaker = session.w.refs[session.dlg.ref];
		npc = speaker.actor >= 0 && speaker.actor < static_cast<int>(session.w.game.actors.size());
		const std::string name = npc ? session.w.game.actors[speaker.actor].name.str() : speaker.id.str();
		pspGothicBigTextScaled(name.c_str(), 14.0f, 4.0f, 0.7f, GU_RGBA(239, 211, 157, 255));
	}
	uiRect(10.0f, 23.0f, 460.0f, 1.0f, GU_RGBA(185, 143, 78, 255));
	// The history page (MW_Box around MW_BookPage), 318 x 204 like the original's 381 x 381 in its 588-wide window.
	// Use the converted original scroll parchment (central unrolled page) when available; dark ink on it, light text on
	// the plain dark panel fallback.
	bool parchment = false;
	pspLoadBookArt(session, true);
	if (s_bookArtOk && s_bookArtTexture.data)
	{
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		const UiPiece page = { 24, 32, 208, 132 };
		pspDrawUiPiece(s_bookArtTexture, page, 8.0f, 27.0f, 318.0f, 205.0f, 0xFFFFFFFFu);
		sceGuDisable(GU_BLEND);
		parchment = true;
#if defined(MWPSP_PROFILE)
		static bool loggedParchment;
		if (!loggedParchment)
		{
			logf("dialog: parchment history page (scroll %dx%d)", s_bookArtTexture.width,
				s_bookArtTexture.height);
			loggedParchment = true;
		}
#endif
	}
	else
		uiRect(8.0f, 27.0f, 318.0f, 205.0f, GU_RGBA(20, 17, 13, 255));
	pspFrame("menu_thin_border", 8.0f, 27.0f, 318.0f, 205.0f);
	const unsigned int dialogueInk = parchment ? GU_RGBA(38, 27, 16, 255) : GU_RGBA(239, 232, 215, 255);
	for (int i = s_dialogueScroll; i < static_cast<int>(textLines.size())
		&& i < s_dialogueScroll + kPspDialogueTextRows; ++i)
		pspGothicTextScaled(textLines[i].c_str(), 16.0f, 34.0f + (i - s_dialogueScroll) * 12.0f, 0.62f,
			dialogueInk);
	// The page's scrollbar (MW_VScroll): the original track and thumb, proportional to the text shown.
	if (static_cast<int>(textLines.size()) > kPspDialogueTextRows)
	{
		static PlatformTexture track{}, thumb{};
		static bool trackTried = false, trackOk = false, thumbTried = false, thumbOk = false;
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		if (pspLoadNamedUiTexture("menu_scroll_bar_vert", track, trackTried, trackOk))
		{
			UiPiece full = { 0, 0, track.width, track.height };
			pspDrawUiPiece(track, full, 313.0f, 34.0f, 9.0f, 192.0f, 0xFFFFFFFFu);
		}
		if (pspLoadNamedUiTexture("menu_scroll_button_vert", thumb, thumbTried, thumbOk))
		{
			const float frac = static_cast<float>(kPspDialogueTextRows) / static_cast<float>(textLines.size());
			const float thumbH = std::max(14.0f, 192.0f * frac);
			const int maxScroll = std::max(1, static_cast<int>(textLines.size()) - kPspDialogueTextRows);
			const float thumbY = 34.0f + (192.0f - thumbH) * (static_cast<float>(s_dialogueScroll) / maxScroll);
			UiPiece full = { 0, 0, thumb.width, thumb.height };
			pspDrawUiPiece(thumb, full, 313.0f, thumbY, 9.0f, thumbH, 0xFFFFFFFFu);
		}
		sceGuDisable(GU_BLEND);
	}
	// Right column: the disposition bar (MW_Progress_Blue + its "N/100" text) for an NPC.
	if (npc)
	{
		const int disposition = std::max(0, std::min(100, session.w.disposition(session.dlg.ref)));
		uiRect(336.0f, 27.0f, 136.0f, 12.0f, GU_RGBA(8, 7, 5, 255));
		static PlatformTexture blue{};
		static bool blueTried = false, blueOk = false;
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		if (pspLoadNamedUiTexture("menu_bar_blue", blue, blueTried, blueOk))
		{
			UiPiece full = { 0, 0, blue.width, blue.height };
			pspDrawUiPiece(blue, full, 337.0f, 28.0f, 134.0f * (disposition / 100.0f), 10.0f, 0xFFFFFFFFu);
		}
		else
			uiRect(337.0f, 28.0f, 134.0f * (disposition / 100.0f), 10.0f, GU_RGBA(64, 106, 224, 235));
		sceGuDisable(GU_BLEND);
		char label[16];
		std::snprintf(label, sizeof(label), "%d/100", disposition);
		uiTextScaled(label, 470.0f - pspUiTextWidthScaled(label, 0.55f), 27.0f, 0.55f,
			GU_RGBA(255, 242, 211, 255));
	}
	// The topic list (MW_SimpleList): ten rows, focus kept in view. Service rows lead the list (3DS uiWrapList's
	// lead): slightly brighter labels and the divider between services and topics.
	const int listRows = 10;
	const int serviceCount = pspDialogueServiceCount(session);
	const int first = std::max(0, std::min(s_dialogueFocus - listRows / 2,
		std::max(0, static_cast<int>(rows.size()) - listRows)));
	// (a long topic is clipped by the list column, as the original list clips its items)
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuScissor(336, 44, 136, 170);
	for (int i = first; i < static_cast<int>(rows.size()) && i < first + listRows; ++i)
	{
		const float y = 46.0f + (i - first) * 16.0f;
		if (i == s_dialogueFocus)
			pspFocusRect(334.0f, y - 2.0f, 142.0f, 15.0f);
		const bool service = i < serviceCount;
		uiTextScaled(rows[i].c_str(), 338.0f, y, 0.6f, i == s_dialogueFocus
			? GU_RGBA(255, 242, 211, 255)
			: service ? GU_RGBA(239, 211, 157, 255) : GU_RGBA(205, 184, 145, 255));
	}
	if (serviceCount > 0 && serviceCount < static_cast<int>(rows.size())
		&& serviceCount >= first && serviceCount < first + listRows)
	{
		const float lineY = 46.0f + (serviceCount - first) * 16.0f - 3.0f;
		uiRect(338.0f, lineY, 128.0f, 1.0f, GU_RGBA(185, 143, 78, 255));
	}
	sceGuScissor(0, 0, 480, 272);
	// The Goodbye button (MW_Button) with the game's own sGoodbye caption; Circle is the PSP's Goodbye.
	pspFrame("menu_button_frame", 336.0f, 210.0f, 136.0f, 20.0f);
	{
		const std::string bye = session.w.game.gmst("sgoodbye", "Goodbye");
		const float w = pspUiTextWidthScaled(bye.c_str(), 0.62f);
		uiTextScaled(bye.c_str(), 336.0f + (136.0f - w) * 0.5f, 213.0f, 0.62f, GU_RGBA(239, 211, 157, 255));
	}
	// Hints: the page scroll, the selection and the Goodbye control.
	uiHintScaled("L/R SCROLL   CROSS CHOOSE   CIRCLE GOODBYE", 14.0f, 242.0f, 0.55f,
		GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspTravel(Session& session)
{
	const int ref = session.barterRef;
	if (ref < 0 || ref >= static_cast<int>(session.w.refs.size()))
		return;
	const int actor = session.w.refs[ref].actor;
	if (actor < 0 || actor >= static_cast<int>(session.w.game.actors.size()))
		return;
	const ActorDef& definition = session.w.game.actors[actor];
	const int count = static_cast<int>(definition.travel.size());
	if (s_travelFocus >= count) s_travelFocus = std::max(0, count - 1);
	s_travelScroll = std::max(0, std::min(s_travelScroll, std::max(0, count - 6)));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26,22,18,245));
	pspFrame("menu_thick_border", 28.0f, 20.0f, 424.0f, 232.0f);
	uiText("TRAVEL", 46.0f, 35.0f, GU_RGBA(239,211,157,255));
	char gold[32];
	std::snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	uiText(gold, 340.0f, 35.0f, GU_RGBA(205,184,145,255));
	pspDialogRule(55.0f);
	for (int i = s_travelScroll; i < count && i < s_travelScroll + 6; ++i)
	{
		const float y = 69.0f + (i - s_travelScroll) * 24.0f;
		if (i == s_travelFocus)
			pspFocusRect(42.0f, y - 3.0f, 396.0f, 21.0f);
		std::string label = session.w.game.cellLabel(definition.travel[i].cell);
		label += "   " + std::to_string(session.travelPrice(ref, definition.travel[i])) + "G";
		if (label.size() > 40) label.resize(40);
		uiText(label.c_str(), 50.0f, y, i == s_travelFocus ? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
	}
	pspDrawListScrollbar(430.0f, 66.0f, 144.0f, s_travelScroll, 6, count);
	uiText("CROSS TRAVEL   CIRCLE BACK", 46.0f, 226.0f, GU_RGBA(205,184,145,255));
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspPersuade(Session& session)
{
	if (session.dlg.ref < 0 || session.dlg.ref >= static_cast<int>(session.w.refs.size()))
		return;
	static const char* const gmst[6] = { "sadmire", "sintimidate", "staunt", "sbribe 10 gold", "sbribe 100 gold", "sbribe 1000 gold" };
	static const char* const fallback[6] = { "Admire", "Intimidate", "Taunt", "Bribe 10 Gold", "Bribe 100 Gold", "Bribe 1000 Gold" };
	static const int costs[6] = { 0, 0, 0, 10, 100, 1000 };
	const int gold = session.w.itemCount("gold_001");
	s_persuadeFocus = std::max(0, std::min(s_persuadeFocus, 5));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	pspDialogPanel();
	uiText("PERSUASION", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	const std::string disposition = "DISPOSITION " + std::to_string(session.w.disposition(session.dlg.ref));
	uiText(disposition.c_str(), 280.0f, 35.0f, GU_RGBA(205, 184, 145, 255));
	pspDialogRule(55.0f);
	for (int i = 0; i < 6; ++i)
	{
		const int y = 66 + i * 22;
		const bool affordable = costs[i] <= gold;
		if (i == s_persuadeFocus)
			pspFocusRect(40.0f, y - 2.0f, 400.0f, 20.0f);
		const std::string label = session.w.game.gmst(gmst[i], fallback[i]);
		uiText(label.c_str(), 48.0f, y, !affordable ? GU_RGBA(112, 100, 82, 255)
			: i == s_persuadeFocus ? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		const std::string chance = std::to_string(static_cast<int>(session.persuadeChance(session.dlg.ref, i))) + "%";
		uiText(chance.c_str(), 376.0f, y, affordable ? GU_RGBA(205, 184, 145, 255) : GU_RGBA(112, 100, 82, 255));
	}
	char purse[32];
	snprintf(purse, sizeof(purse), "GOLD %d", gold);
	uiText(purse, 46.0f, 211.0f, GU_RGBA(205, 184, 145, 255));
	uiText("CROSS ATTEMPT  CIRCLE BACK", 46.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspSpellShop(Session& session)
{
	const std::vector<std::string> spells = pspSpellsForSale(session);
	s_spellShopFocus = spells.empty() ? 0 : std::max(0, std::min(s_spellShopFocus, static_cast<int>(spells.size()) - 1));
	const int ref = session.barterRef;
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	pspDialogPanel();
	uiText("SPELLS", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	char gold[32];
	snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	uiText(gold, 342.0f, 35.0f, GU_RGBA(205, 184, 145, 255));
	pspDialogRule(55.0f);
	if (spells.empty())
		uiText("NOTHING YOU DO NOT ALREADY KNOW", 48.0f, 68.0f, GU_RGBA(205, 184, 145, 255));
	for (int i = 0; i < static_cast<int>(spells.size()); ++i)
	{
		const int y = 61 + (i - std::max(0, s_spellShopFocus - 5)) * 17;
		if (i < std::max(0, s_spellShopFocus - 5) || i >= std::max(0, s_spellShopFocus - 5) + 9)
			continue;
		const SpellDef& spell = session.w.game.spells.at(spells[i]);
		if (i == s_spellShopFocus)
			pspFocusRect(40.0f, y - 2.0f, 400.0f, 16.0f);
		std::string name = spell.name;
		if (name.size() > 39)
			name.resize(39);
		uiText(name.c_str(), 48.0f, y, i == s_spellShopFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		const int price = ref >= 0 ? session.barterPrice(ref,
			std::max(1, static_cast<int>(spell.cost * session.w.game.gmstf("fspellvaluemult", 10.0f))), true) : 0;
		const std::string priceText = std::to_string(price) + "G";
		uiText(priceText.c_str(), 394.0f, y, GU_RGBA(205, 184, 145, 255));
	}
	pspDrawListScrollbar(430.0f, 58.0f, 153.0f, std::max(0, s_spellShopFocus - 5), 9,
		static_cast<int>(spells.size()));
	uiText("CROSS LEARN SELECTED SPELL", 46.0f, 224.0f, GU_RGBA(205, 184, 145, 255));
	uiText("UP/DOWN CHOOSE  CIRCLE DONE", 46.0f, 242.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspTraining(Session& session)
{
	int best[3];
	session.trainerSkills(best);
	const int ref = session.barterRef;
	const int actor = ref >= 0 && ref < static_cast<int>(session.w.refs.size()) ? session.w.refs[ref].actor : -1;
	const std::string title = actor >= 0 && actor < static_cast<int>(session.w.game.actors.size())
		? session.w.game.actors[actor].name.str() : "TRAINING";
	s_trainingFocus = std::max(0, std::min(s_trainingFocus, 2));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	pspDialogPanel();
	uiText("TRAINING", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	char gold[32];
	snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	uiText(gold, 342.0f, 35.0f, GU_RGBA(205, 184, 145, 255));
	uiText(title.c_str(), 46.0f, 53.0f, GU_RGBA(239, 211, 157, 255));
	pspDialogRule(74.0f);
	for (int i = 0; i < 3; ++i)
	{
		const int y = 81 + i * 31;
		if (i == s_trainingFocus)
			pspFocusRect(40.0f, y - 3.0f, 400.0f, 24.0f);
		if (best[i] < 0 || best[i] >= 27)
		{
			uiText("NO TRAINING AVAILABLE", 48.0f, y, GU_RGBA(205, 184, 145, 255));
			continue;
		}
		const std::string label = skillName(session.w, best[i]) + "   "
			+ std::to_string(session.w.stats.skills[best[i]]) + " -> "
			+ std::to_string(session.w.stats.skills[best[i]] + 1);
		const std::string price = std::to_string(session.trainPrice(best[i])) + "G";
		uiText(label.c_str(), 48.0f, y, i == s_trainingFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		uiText(price.c_str(), 385.0f, y, GU_RGBA(205, 184, 145, 255));
	}
	uiText("CROSS TRAIN ONE POINT", 46.0f, 224.0f, GU_RGBA(205, 184, 145, 255));
	uiText("UP/DOWN CHOOSE  CIRCLE DONE", 46.0f, 242.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspRepair(Session& session)
{
	std::vector<int> items;
	for (size_t i = 0; i < session.w.inventory.size(); ++i)
	{
		const InventoryItem& item = session.w.inventory[i];
		const Object* object = session.w.game.object(item.id);
		if (object && object->health > 0 && (object->recType == REC_WEAP || object->recType == REC_ARMO)
			&& session.itemCondition(item) < object->health)
			items.push_back(static_cast<int>(i));
	}
	s_repairFocus = items.empty() ? 0 : std::max(0, std::min(s_repairFocus, static_cast<int>(items.size()) - 1));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	pspDialogPanel();
	if (session.repairRef >= 0)
		uiText("SMITH REPAIR", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	else
	{
		const Object* tool = session.repairTool >= 0 && session.repairTool < static_cast<int>(session.w.inventory.size())
			? session.w.game.object(session.w.inventory[session.repairTool].id) : nullptr;
		const int uses = tool ? (session.w.inventory[session.repairTool].condition >= 0
			? session.w.inventory[session.repairTool].condition : tool->uses > 0 ? tool->uses : 10) : 0;
		std::string title = tool ? "REPAIR WITH " + tool->name.str() + " (" + std::to_string(uses) + ")" : "REPAIR TOOL USED UP";
		if (title.size() > 35) title.resize(35);
		uiText(title.c_str(), 46.0f, 35.0f, tool ? GU_RGBA(239,211,157,255) : GU_RGBA(190,100,84,255));
	}
	char gold[32];
	if (session.repairRef >= 0)
		snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	else
		snprintf(gold, sizeof(gold), "ARMORER %d", session.w.stats.skills[1]);
	uiText(gold, 342.0f, 35.0f, GU_RGBA(205, 184, 145, 255));
	pspDialogRule(55.0f);
	if (items.empty())
		uiText("NOTHING NEEDS REPAIR", 48.0f, 72.0f, GU_RGBA(205, 184, 145, 255));
	const int first = std::max(0, s_repairFocus - 7);
	for (int row = 0; row < 8 && first + row < static_cast<int>(items.size()); ++row)
	{
		const int index = first + row;
		const InventoryItem& item = session.w.inventory[items[index]];
		const Object* object = session.w.game.object(item.id);
		const int y = 62 + row * 19;
		if (index == s_repairFocus)
			pspFocusRect(40.0f, y - 2.0f, 400.0f, 18.0f);
		std::string label = object->name;
		if (label.size() > 25) label.resize(25);
		label += "  " + std::to_string(session.itemCondition(item)) + "/" + std::to_string(object->health);
		uiText(label.c_str(), 48.0f, y, index == s_repairFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		if (session.repairRef >= 0)
		{
			const int price = session.repairPrice(session.repairRef, item);
			const std::string priceText = std::to_string(price) + "G";
			uiText(priceText.c_str(), 390.0f, y, price <= session.w.itemCount("gold_001")
				? GU_RGBA(205, 184, 145, 255) : GU_RGBA(150, 100, 84, 255));
		}
		else
		{
			char chance[16];
			snprintf(chance, sizeof(chance), "%.0f%%", session.repairChance());
			uiText(chance, 390.0f, y, session.repairTool >= 0
				? GU_RGBA(205,184,145,255) : GU_RGBA(150,100,84,255));
		}
	}
	pspDrawListScrollbar(430.0f, 60.0f, 152.0f, first, 8, static_cast<int>(items.size()));
	uiText(session.repairRef >= 0 ? "CROSS REPAIR   UP/DOWN CHOOSE   CIRCLE BACK"
		: "CROSS TRY REPAIR   UP/DOWN CHOOSE   CIRCLE INVENTORY", 46.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

int pspEnchantRanges(int type)
{
	return type == 3 ? 1 : type == 1 ? 6 : 7;
}

std::vector<SpellEffect> pspUsableEnchantEffects(Session& session, int ranges)
{
	std::vector<SpellEffect> usable;
	for (const SpellEffect& known : session.knownEffects())
	{
		const SpellEffect effect = session.newEffect(known, ranges);
		const int flags = session.effectFlags(effect.effect);
		const bool allowed = (effect.range == 0 && (flags & 0x40) && (ranges & 1))
			|| (effect.range == 1 && (ranges & 2)) || (effect.range == 2 && (ranges & 4));
		if (allowed)
			usable.push_back(effect);
	}
	return usable;
}

void drawPspEnchant(Session& session)
{
	std::vector<int> items, gems;
	session.enchantChoices(items, gems);
	if (std::find(items.begin(), items.end(), session.enchantItem) == items.end())
		session.enchantItem = items.empty() ? -1 : items.front();
	if (std::find(gems.begin(), gems.end(), session.enchantGem) == gems.end())
		session.enchantGem = gems.empty() ? -1 : gems.front();
	session.syncEnchantName();
	const Object* item = session.enchantItem >= 0 ? session.w.game.object(session.w.inventory[session.enchantItem].id) : nullptr;
	const int types = castTypesFor(item);
	if (session.enchantType < 0 || !(types & (1 << session.enchantType)))
		for (int type = 0; type < 4; ++type)
			if (types & (1 << type)) { session.enchantType = type; break; }
	const std::vector<SpellEffect> known = pspUsableEnchantEffects(session, pspEnchantRanges(session.enchantType));
	const Session::EnchantCalc calc = session.enchantCalc();
	const int soul = session.enchantGem >= 0 ? session.w.soulValue(session.w.inventory[session.enchantGem]) : 0;
	s_enchantCatalogFocus = known.empty() ? 0 : std::max(0, std::min(s_enchantCatalogFocus, static_cast<int>(known.size()) - 1));
	s_enchantEffectFocus = session.makeEffects.empty() ? 0 : std::max(0, std::min(s_enchantEffectFocus, static_cast<int>(session.makeEffects.size()) - 1));
	s_enchantFocus = std::max(0, std::min(s_enchantFocus, 6));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	// (the last row and the single 97-character hint line used to overlap at the bottom, and the hint ran off the
	// screen's right edge: the rows are 15 px apart and the controls are two short lines inside the panel)
	uiRect(20.0f, 14.0f, 440.0f, 244.0f, GU_RGBA(26, 22, 18, 245));
	pspFrame("menu_thick_border", 20.0f, 14.0f, 440.0f, 244.0f);
	uiText("ENCHANTING", 36.0f, 27.0f, GU_RGBA(239, 211, 157, 255));
	char gold[32];
	snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	uiText(gold, 366.0f, 27.0f, GU_RGBA(205, 184, 145, 255));
	auto row = [&](int focus, int y, const std::string& label, const std::string& value) {
		if (s_enchantFocus == focus)
			pspFocusRect(31.0f, static_cast<float>(y - 2), 410.0f, 15.0f);
		uiText(label.c_str(), 38.0f, static_cast<float>(y), GU_RGBA(158, 143, 119, 255));
		uiText(value.c_str(), 132.0f, static_cast<float>(y), s_enchantFocus == focus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	};
	const Object* gem = session.enchantGem >= 0 ? session.w.game.object(session.w.inventory[session.enchantGem].id) : nullptr;
	row(0, 42, "ITEM", item ? item->name : "None available");
	row(1, 57, "SOUL GEM", gem ? gem->name + " / " + std::to_string(soul) : "None available");
	row(2, 72, "CAST TYPE", session.enchantType >= 0 ? kCastNames[session.enchantType] : "Unavailable");
	uiText("KNOWN EFFECTS", 38.0f, 88.0f, GU_RGBA(239, 211, 157, 255));
	if (known.empty())
		uiText("Learn spells to discover effects", 42.0f, 100.0f, GU_RGBA(150, 135, 112, 255));
	for (int i = 0; i < 4 && s_enchantCatalogFocus + i < static_cast<int>(known.size()); ++i)
	{
		const int index = s_enchantCatalogFocus + i;
		const int y = 100 + i * 13;
		if (s_enchantFocus == 3 && i == 0)
			pspFocusRect(34.0f, static_cast<float>(y - 2), 188.0f, 14.0f);
		std::string label = session.effectLabel(known[index].effect, -1, -1);
		if (label.size() > 25) label.resize(25);
		uiText(label.c_str(), 40.0f, static_cast<float>(y), s_enchantFocus == 3 && i == 0
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	uiText("EFFECTS", 250.0f, 88.0f, GU_RGBA(239, 211, 157, 255));
	for (int i = 0; i < 4 && i < static_cast<int>(session.makeEffects.size()); ++i)
	{
		const SpellEffect& effect = session.makeEffects[i];
		static const char* const ranges[] = { "Self", "Touch", "Target" };
		const int y = 100 + i * 13;
		if (s_enchantFocus == 4 && i == s_enchantEffectFocus)
			pspFocusRect(244.0f, static_cast<float>(y - 2), 198.0f, 14.0f);
		std::string label = session.effectLabel(effect.effect, effect.skill, effect.attribute);
		if (!(session.effectFlags(effect.effect) & 0x8))
			label += " " + std::to_string(effect.min) + "-" + std::to_string(effect.max);
		if (!(session.effectFlags(effect.effect) & 0x4) && session.enchantType != 3)
			label += " " + std::to_string(effect.duration) + "s";
		if (effect.range >= 0 && effect.range < 3)
			label += " " + std::string(ranges[effect.range]);
		if (label.size() > 34) label.resize(34);
		uiText(label.c_str(), 250.0f, static_cast<float>(y), s_enchantFocus == 4 && i == s_enchantEffectFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	char metrics[80];
	snprintf(metrics, sizeof(metrics), "POINTS %.0f / %.0f   SOUL %d", calc.points, calc.capacity, soul);
	uiText(metrics, 38.0f, 158.0f, calc.points <= calc.capacity ? GU_RGBA(205, 184, 145, 255) : GU_RGBA(220, 100, 84, 255));
	if (session.enchanterRef >= 0)
		snprintf(metrics, sizeof(metrics), "PRICE %dG", calc.price);
	else
		snprintf(metrics, sizeof(metrics), "CHANCE %d%%", std::max(0, static_cast<int>(calc.chance)));
	uiText(metrics, 38.0f, 172.0f, GU_RGBA(205, 184, 145, 255));
	static const char* const editFields[5] = { "RANGE", "MINIMUM", "MAXIMUM", "DURATION", "AREA" };
	uiText((std::string("EDIT ") + editFields[s_enchantEditField]).c_str(), 250.0f, 172.0f,
		GU_RGBA(158, 143, 119, 255));
	const std::string name = session.makeName.empty() ? "(unnamed)" : session.makeName;
	row(5, 189, "NAME", name);
	row(6, 205, session.enchanterRef >= 0 ? "BUY" : "ENCHANT", session.enchanterRef >= 0
		? std::to_string(calc.price) + "G" : "Attempt creation");
	uiText("UP/DOWN FOCUS  L/R EFFECT  LEFT/RIGHT EDIT", 28.0f, 219.0f, GU_RGBA(175, 159, 134, 255));
	uiText("SQUARE FIELD  CROSS CHOOSE  TRIANGLE REMOVE  CIRCLE BACK", 28.0f, 237.0f,
		GU_RGBA(175, 159, 134, 255));
	if (session.makePick)
	{
		const int count = session.makePick == 1 ? 27 : 8;
		s_enchantPickerFocus = std::max(0, std::min(s_enchantPickerFocus, count - 1));
		uiRect(70.0f, 48.0f, 340.0f, 174.0f, GU_RGBA(18, 16, 14, 255));
		uiText(session.makePick == 1 ? "CHOOSE SKILL" : "CHOOSE ATTRIBUTE", 90.0f, 61.0f, GU_RGBA(239, 211, 157, 255));
		for (int i = 0; i < 7; ++i)
		{
			const int index = (s_enchantPickerFocus / 7) * 7 + i;
			if (index >= count) break;
			const std::string label = session.makePick == 1 ? skillName(session.w, index) : attrName(session.w, index);
			const int x = 90 + (i % 2) * 160;
			const int y = 89 + (i / 2) * 27;
			if (index == s_enchantPickerFocus)
				pspFocusRect(static_cast<float>(x - 3), static_cast<float>(y - 2), 145.0f, 20.0f);
			uiText(label.c_str(), static_cast<float>(x), static_cast<float>(y), GU_RGBA(230, 215, 187, 255));
		}
		uiText("UP/DOWN CHOOSE  CROSS CONFIRM  CIRCLE CANCEL", 92.0f, 199.0f, GU_RGBA(205, 184, 145, 255));
	}
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspSpellmake(Session& session)
{
	static const char* const editFields[5] = { "RANGE", "MINIMUM", "MAXIMUM", "DURATION", "AREA" };
	const std::vector<SpellEffect> known = pspUsableEnchantEffects(session, 7);
	s_enchantCatalogFocus = known.empty() ? 0 : std::max(0, std::min(s_enchantCatalogFocus, static_cast<int>(known.size()) - 1));
	s_enchantEffectFocus = session.makeEffects.empty() ? 0 : std::max(0, std::min(s_enchantEffectFocus, static_cast<int>(session.makeEffects.size()) - 1));
	s_enchantFocus = std::max(0, std::min(s_enchantFocus, 3));
	const float cost = session.madeSpellCost(session.makeEffects);
	const int price = session.spellmakePrice(nullptr);
	SpellDef made;
	made.type = 0;
	made.cost = std::max(1, static_cast<int>(cost));
	made.effects = session.makeEffects;
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(20.0f, 14.0f, 440.0f, 244.0f, GU_RGBA(26, 22, 18, 245));
	pspFrame("menu_thick_border", 20.0f, 14.0f, 440.0f, 244.0f);
	uiText("SPELLMAKING", 36.0f, 27.0f, GU_RGBA(239, 211, 157, 255));
	char gold[32];
	snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	uiText(gold, 366.0f, 27.0f, GU_RGBA(205, 184, 145, 255));
	uiText("KNOWN EFFECTS", 38.0f, 48.0f, GU_RGBA(239, 211, 157, 255));
	uiText("SPELL EFFECTS", 250.0f, 48.0f, GU_RGBA(239, 211, 157, 255));
	if (known.empty())
		uiText("Learn spells to discover effects", 42.0f, 66.0f, GU_RGBA(150, 135, 112, 255));
	for (int i = 0; i < 8 && s_enchantCatalogFocus + i < static_cast<int>(known.size()); ++i)
	{
		const int index = s_enchantCatalogFocus + i;
		const int y = 64 + i * 14;
		if (s_enchantFocus == 0 && i == 0)
			pspFocusRect(34.0f, static_cast<float>(y - 2), 188.0f, 14.0f);
		std::string label = session.effectLabel(known[index].effect, -1, -1);
		if (label.size() > 25) label.resize(25);
		uiText(label.c_str(), 40.0f, static_cast<float>(y), s_enchantFocus == 0 && i == 0
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	for (int i = 0; i < 8 && i < static_cast<int>(session.makeEffects.size()); ++i)
	{
		const SpellEffect& effect = session.makeEffects[i];
		const int y = 64 + i * 14;
		if (s_enchantFocus == 1 && i == s_enchantEffectFocus)
			pspFocusRect(244.0f, static_cast<float>(y - 2), 198.0f, 14.0f);
		std::string label = session.effectLabel(effect.effect, effect.skill, effect.attribute);
		if (!(session.effectFlags(effect.effect) & 0x8))
			label += " " + std::to_string(effect.min) + "-" + std::to_string(effect.max);
		if (!(session.effectFlags(effect.effect) & 0x4))
			label += " " + std::to_string(effect.duration) + "s";
		if (effect.range >= 0 && effect.range < 3)
			label += std::string(" ") + (effect.range == 0 ? "Self" : effect.range == 1 ? "Touch" : "Target");
		if (label.size() > 34) label.resize(34);
		uiText(label.c_str(), 250.0f, static_cast<float>(y), s_enchantFocus == 1 && i == s_enchantEffectFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	char info[80];
	snprintf(info, sizeof(info), "MAGICKA COST %.0f   BUY %dG   CAST CHANCE %d%%", cost, price,
		std::max(0, session.makeEffects.empty() ? 0 : session.castChance(made)));
	uiText(info, 38.0f, 187.0f, GU_RGBA(205, 184, 145, 255));
	uiText((std::string("NAME: ") + (session.makeName.empty() ? "(unnamed)" : session.makeName)).c_str(),
		38.0f, 204.0f, s_enchantFocus == 2 ? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	uiText((std::string("EDIT ") + editFields[s_enchantEditField]).c_str(),
		300.0f, 204.0f, GU_RGBA(158, 143, 119, 255));
	uiText("CROSS ADD / RENAME / BUY  UP/DOWN FOCUS  L/R EFFECT  SQUARE FIELD",
		28.0f, 221.0f, GU_RGBA(175, 159, 134, 255));
	uiText("LEFT/RIGHT EDIT  TRIANGLE REMOVE  CIRCLE BACK", 28.0f, 239.0f, GU_RGBA(175, 159, 134, 255));
	if (session.makePick)
	{
		const int count = session.makePick == 1 ? 27 : 8;
		s_enchantPickerFocus = std::max(0, std::min(s_enchantPickerFocus, count - 1));
		uiRect(70.0f, 48.0f, 340.0f, 174.0f, GU_RGBA(18, 16, 14, 255));
		uiText(session.makePick == 1 ? "CHOOSE SKILL" : "CHOOSE ATTRIBUTE", 90.0f, 61.0f, GU_RGBA(239, 211, 157, 255));
		for (int i = 0; i < 7; ++i)
		{
			const int index = (s_enchantPickerFocus / 7) * 7 + i;
			if (index >= count) break;
			const std::string label = session.makePick == 1 ? skillName(session.w, index) : attrName(session.w, index);
			const int x = 90 + (i % 2) * 160;
			const int y = 89 + (i / 2) * 27;
			if (index == s_enchantPickerFocus)
				pspFocusRect(static_cast<float>(x - 3), static_cast<float>(y - 2), 145.0f, 20.0f);
			uiText(label.c_str(), static_cast<float>(x), static_cast<float>(y), GU_RGBA(230, 215, 187, 255));
		}
		uiText("UP/DOWN CHOOSE  CROSS CONFIRM  CIRCLE CANCEL", 92.0f, 199.0f, GU_RGBA(205, 184, 145, 255));
	}
	sceGuEnable(GU_DEPTH_TEST);
}

std::vector<int> pspInventoryRows(const Session& session)
{
	std::vector<int> rows;
	const int tab = std::max(0, std::min(session.invTab, 4));
	for (size_t i = 0; i < session.w.inventory.size(); ++i)
	{
		const InventoryItem& item = session.w.inventory[i];
		if (item.id == "gold_001")
			continue;
		const Object* object = session.w.game.object(item.id);
		const bool weapon = object && object->recType == REC_WEAP;
		const bool apparel = object && (object->recType == REC_ARMO || object->recType == REC_CLOT);
		const bool magic = object && (object->magic || object->recType == REC_ALCH || object->scroll);
		const bool matches = tab == 0 || !object
			|| (tab == 1 && weapon) || (tab == 2 && apparel)
			|| (tab == 3 && magic) || (tab == 4 && !weapon && !apparel && !magic);
		if (matches)
			rows.push_back(static_cast<int>(i));
	}
	sortListed(session.w.game, rows, [&](int index) {
		const InventoryItem& item = session.w.inventory[index];
		return ItemListed{ session.w.game.object(item.id), item.equipped, item.condition, item.charge };
	});
	return rows;
}

void drawPspContainer(Session& session)
{
	if (session.containerRef < 0 || session.containerRef >= static_cast<int>(session.w.refs.size()))
		return;
	Ref& container = session.w.refs[session.containerRef];
	const bool canPut = !session.pickpocketing;
	if (!canPut)
		session.containerPutting = false;
	const bool putting = session.containerPutting && canPut;
	const std::vector<int> inventoryRows = putting ? pspInventoryRows(session) : std::vector<int>();
	const int count = putting ? static_cast<int>(inventoryRows.size()) : static_cast<int>(container.contents.size());
	s_containerFocus = count > 0 ? std::max(0, std::min(s_containerFocus, count - 1)) : 0;
	s_containerScroll = std::max(0, std::min(s_containerScroll, std::max(0, count - 9)));
	const std::string title = container.obj ? container.obj->name.str() : container.id.str();
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	pspDialogPanel();
	uiText(title.c_str(), 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	if (canPut)
	{
		uiText(putting ? "CONTENTS  L/R" : "CONTENTS", 46.0f, 52.0f,
			putting ? GU_RGBA(205, 184, 145, 255) : GU_RGBA(255, 242, 211, 255));
		uiText(putting ? "INVENTORY" : "INVENTORY  L/R", 245.0f, 52.0f,
			putting ? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	else
		uiText("POCKETS", 46.0f, 52.0f, GU_RGBA(255, 242, 211, 255));
	if (count == 0)
		uiText(putting ? "NO ITEMS" : "EMPTY", 48.0f, 78.0f, GU_RGBA(205, 184, 145, 255));
	for (int row = s_containerScroll; row < count && row < s_containerScroll + 9; ++row)
	{
		const int y = 69 + (row - s_containerScroll) * 16;
		const Object* object = nullptr;
		int amount = 0;
		if (putting)
		{
			const InventoryItem& item = session.w.inventory[inventoryRows[row]];
			object = session.w.game.object(item.id);
			amount = item.count;
		}
		else
		{
			const ContentItem& item = container.contents[row];
			object = session.w.game.object(item.second);
			amount = stockCount(item.first);
		}
		if (row == s_containerFocus)
			pspFocusRect(40.0f, y - 2.0f, 400.0f, 15.0f);
		std::string label = object ? object->name.str() : "Unknown item";
		if (amount > 1)
			label += " x" + std::to_string(amount);
		if (label.size() > 49)
			label.resize(49);
		const bool icon = object && object->iconIx >= 0 && pspDrawItemIcon(object->iconIx, 43.0f, y - 1.0f, 14.0f);
		uiText(label.c_str(), icon ? 61.0f : 48.0f, y, row == s_containerFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	pspDrawListScrollbar(430.0f, 67.0f, 144.0f, s_containerScroll, 9, count);
	if (session.companionWarning)
	{
		uiRect(45.0f, 88.0f, 390.0f, 82.0f, GU_RGBA(12, 10, 8, 245));
		uiText("COMPANION WILL LEAVE IF YOU CLOSE", 60.0f, 103.0f, GU_RGBA(255, 211, 157, 255));
		uiText("CROSS LET THEM LEAVE  CIRCLE RETURN", 60.0f, 133.0f, GU_RGBA(239, 232, 215, 255));
	}
	const bool corpse = (container.recType == REC_NPC_ || container.recType == REC_CREA) && container.dead;
	uiText(canPut ? "UP/DOWN CHOOSE  CROSS TRANSFER  L/R PAGE" : "UP/DOWN CHOOSE  CROSS TAKE",
		46.0f, 224.0f, GU_RGBA(205, 184, 145, 255));
	uiText(corpse ? "SQUARE TAKE ALL  TRIANGLE DISPOSE  CIRCLE CLOSE" :
		(putting ? "CIRCLE CLOSE" : "SQUARE TAKE ALL  CIRCLE CLOSE"),
		46.0f, 242.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspInventory(Session& session)
{
	const std::vector<int> rows = pspInventoryRows(session);
	if (s_inventoryFocus >= static_cast<int>(rows.size()))
		s_inventoryFocus = rows.empty() ? 0 : static_cast<int>(rows.size()) - 1;
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	pspDialogPanel();
	uiText(session.w.game.gmst("sinventory", "Inventory").c_str(), 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	static const char* const tabKeys[5] = { "salltab", "sweapontab", "sappareltab", "smagictab", "smisctab" };
	static const char* const tabNames[5] = { "All", "Weapon", "Apparel", "Magic", "Misc" };
	const int tab = std::max(0, std::min(session.invTab, 4));
	// The original inventory tabs (All / Weapon / Apparel / Magic / Misc) are all visible; L/R switches them.
	for (int t = 0; t < 5; ++t)
	{
		const float tx = 44.0f + t * 78.0f;
		std::string label = session.w.game.gmstLabel(tabKeys[t], tabNames[t]);
		if (label.size() > 10)
			label.resize(10);
		if (t == tab)
			pspFocusRect(tx - 4.0f, 49.0f, 74.0f, 17.0f);
		uiText(label.c_str(), tx, 52.0f, t == tab ? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	// Gold and the encumbrance load, right-aligned as in the original's header.
	const float loadWeight = session.w.encumbrance();
	const float carryMax = session.w.game.gmstf("fencumbrancestrmult", 5.0f)
		* session.w.stats.attributes[ATTR_STRENGTH];
	char header[80];
	std::snprintf(header, sizeof(header), "WEIGHT %d/%d   GOLD %d",
		static_cast<int>(std::ceil(loadWeight - 0.001f)), static_cast<int>(carryMax),
		session.w.itemCount("gold_001"));
	uiText(header, 436.0f - pspUiTextWidth(header), 35.0f,
		loadWeight > carryMax ? GU_RGBA(232, 150, 100, 255) : GU_RGBA(205, 184, 145, 255));
	if (rows.empty())
		uiText("NO ITEMS", 48.0f, 80.0f, GU_RGBA(205, 184, 145, 255));
	// Equipped-gear strip in the left margin (original menu_icon_equip backgrounds + item icons up to 8 items):
	// keeps equipped gear visible while any inventory tab is selected.
	{
		int stripDrawn = 0;
		for (const InventoryItem& item : session.w.inventory)
		{
			if (!item.equipped || item.count <= 0 || stripDrawn >= 8)
				continue;
			const Object* object = session.w.game.object(item.id);
			if (!object || object->iconIx < 0)
				continue;
			const float sx = 34.0f + (stripDrawn % 2) * 21.0f;
			const float sy = 76.0f + (stripDrawn / 2) * 24.0f;
			uiRect(sx, sy, 20.0f, 20.0f, GU_RGBA(20, 17, 13, 255));
			pspDrawAtlasPiece("menu_icon_equip", sx, sy, 20.0f, 20.0f, 44.0f);
			if (pspDrawItemIcon(object->iconIx, sx + 1.0f, sy + 1.0f, 18.0f))
				++stripDrawn;
		}
#if defined(MWPSP_PROFILE)
		if (stripDrawn > 0)
		{
			static int loggedStrip = -1;
			if (stripDrawn != loggedStrip)
			{
				loggedStrip = stripDrawn;
				logf("inventory: equipped strip %d items", stripDrawn);
			}
		}
#endif
	}
	// The original 8-column icon grid with equipped/magic cell backgrounds, selection outline and stack counts.
	constexpr int kCols = 8;
	constexpr float kCell = 40.0f;
	constexpr float kGridX = 80.0f, kGridY = 76.0f;
	static int s_inventoryRowScroll;
	const int totalRows = static_cast<int>((rows.size() + kCols - 1) / kCols);
	int focusRow = rows.empty() ? 0 : s_inventoryFocus / kCols;
	if (focusRow < s_inventoryRowScroll)
		s_inventoryRowScroll = focusRow;
	if (focusRow >= s_inventoryRowScroll + 3)
		s_inventoryRowScroll = focusRow - 2;
	s_inventoryRowScroll = std::max(0, std::min(s_inventoryRowScroll, std::max(0, totalRows - 3)));
	for (int i = 0; i < static_cast<int>(rows.size()); ++i)
	{
		const int row = i / kCols, col = i % kCols;
		if (row < s_inventoryRowScroll || row >= s_inventoryRowScroll + 3)
			continue;
		const float cx = kGridX + col * kCell;
		const float cy = kGridY + (row - s_inventoryRowScroll) * kCell;
		const InventoryItem& item = session.w.inventory[rows[i]];
		const Object* object = session.w.game.object(item.id);
		const bool equipped = item.equipped;
		const bool magic = object && object->magic;
		const char* bg = magic && equipped ? "menu_icon_magic_equip"
			: magic ? "menu_icon_magic" : equipped ? "menu_icon_equip" : nullptr;
		uiRect(cx + 2.0f, cy + 2.0f, kCell - 4.0f, kCell - 4.0f, GU_RGBA(20, 17, 13, 255));
		if (bg)
			pspDrawAtlasPiece(bg, cx + 1.0f, cy + 1.0f, kCell - 2.0f, kCell - 2.0f, 44.0f);
		if (object && object->iconIx >= 0)
			pspDrawItemIcon(object->iconIx, cx + 5.0f, cy + 5.0f, kCell - 10.0f);
		else if (object)
		{
			std::string shortName = object->name.str().substr(0, 3);
			uiTextScaled(shortName.c_str(), cx + 8.0f, cy + 12.0f, 0.6f, GU_RGBA(205, 184, 145, 255));
		}
		if (item.count > 1)
		{
			char count[20];
			std::snprintf(count, sizeof(count), "%d", item.count);
			uiTextScaled(count, cx + kCell - 4.0f - pspUiTextWidthScaled(count, 0.45f), cy + kCell - 11.0f,
				0.45f, GU_RGBA(239, 211, 157, 255));
		}
		if (i == s_inventoryFocus)
		{
			const unsigned int gold = GU_RGBA(255, 242, 211, 255);
			uiRect(cx + 2.0f, cy + 2.0f, kCell - 4.0f, 2.0f, gold);
			uiRect(cx + 2.0f, cy + kCell - 4.0f, kCell - 4.0f, 2.0f, gold);
			uiRect(cx + 2.0f, cy + 4.0f, 2.0f, kCell - 8.0f, gold);
			uiRect(cx + kCell - 4.0f, cy + 4.0f, 2.0f, kCell - 8.0f, gold);
		}
	}
	if (!rows.empty() && s_inventoryFocus >= 0 && s_inventoryFocus < static_cast<int>(rows.size()))
	{
		const InventoryItem& item = session.w.inventory[rows[s_inventoryFocus]];
		const Object* object = session.w.game.object(item.id);
		if (object)
		{
			std::string selected = object->name.str();
			if (selected.size() > 26)
				selected = selected.substr(0, 23) + "...";
			uiTextScaled(selected.c_str(), 48.0f, 198.0f, 0.68f, GU_RGBA(239, 211, 157, 255));
			char details[96];
			std::snprintf(details, sizeof(details), "WT %.1f  VAL %d", object->weight, object->value);
			uiTextScaled(details, 436.0f - pspUiTextWidthScaled(details, 0.68f), 198.0f, 0.68f,
				GU_RGBA(205, 184, 145, 255));
			// The selected item's category stats, matching the 3DS item tooltip (weapon damage/condition, armor
			// rating/condition, tool quality/uses, apparatus quality).
			char stats[128] = {};
			const int condition = item.condition >= 0 ? item.condition : object->health;
			switch (object->recType)
			{
			case REC_WEAP:
				if (object->subtype >= WEAP_BOW && object->subtype <= WEAP_BOLT)
					std::snprintf(stats, sizeof(stats), "ATTACK %d-%d", object->chop[0], object->chop[1]);
				else
					std::snprintf(stats, sizeof(stats), "CHOP %d-%d  SLASH %d-%d  THRUST %d-%d",
						object->chop[0], object->chop[1], object->slash[0], object->slash[1],
						object->thrust[0], object->thrust[1]);
				if (object->health > 0)
				{
					size_t len = std::strlen(stats);
					std::snprintf(stats + len, sizeof(stats) - len, "  COND %d/%d", condition, object->health);
				}
				break;
			case REC_ARMO:
				std::snprintf(stats, sizeof(stats), "ARMOR %d", object->armor);
				if (object->health > 0)
				{
					size_t len = std::strlen(stats);
					std::snprintf(stats + len, sizeof(stats) - len, "  COND %d/%d", condition, object->health);
				}
				break;
			case REC_LOCK:
			case REC_PROB:
			case REC_REPA:
				std::snprintf(stats, sizeof(stats), "QUALITY %.2f  USES %d", object->quality,
					item.condition >= 0 ? item.condition : object->uses);
				break;
			case REC_APPA:
				std::snprintf(stats, sizeof(stats), "QUALITY %.2f", object->quality);
				break;
			default:
				break;
			}
			if (stats[0])
			{
				if (std::strlen(stats) > 44)
					stats[44] = 0;
				uiTextScaled(stats, 48.0f, 211.0f, 0.5f, GU_RGBA(185, 143, 78, 255));
			}
			if (!item.soul.empty())
			{
				char soul[48];
				std::snprintf(soul, sizeof(soul), "SOUL %d", session.w.soulValue(item));
				uiTextScaled(soul, 436.0f - pspUiTextWidthScaled(soul, 0.55f), 211.0f, 0.55f,
					GU_RGBA(205, 184, 145, 255));
			}
		}
	}
	uiHintScaled("DPAD CHOOSE  L/R TAB  CROSS USE  SQUARE DROP  TRI ENCHANT", 46.0f, 226.0f, 0.62f,
		GU_RGBA(205, 184, 145, 255));
	uiHintScaled("SEL+DPAD QUICK  SEL+TRI RECHARGE  CIRCLE BACK", 36.0f, 242.0f, 0.62f,
		GU_RGBA(205, 184, 145, 255));
	if (session.dropCounting)
	{
		const bool hasSelection = !rows.empty() && s_inventoryFocus >= 0 && s_inventoryFocus < static_cast<int>(rows.size());
		const int have = hasSelection ? session.w.inventory[rows[s_inventoryFocus]].count : 0;
		if (have <= 1)
			session.dropCounting = false;
		else
		{
			session.dropCount = std::max(1, std::min(have, session.dropCount));
			uiRect(62.0f, 76.0f, 356.0f, 112.0f, GU_RGBA(12,10,8,248));
			uiRect(62.0f, 76.0f, 356.0f, 2.0f, GU_RGBA(185,143,78,255));
			uiText("DROP STACK", 82.0f, 92.0f, GU_RGBA(239,211,157,255));
			const InventoryItem& item = session.w.inventory[rows[s_inventoryFocus]];
			const Object* object = session.w.game.object(item.id);
			std::string amount = (object ? object->name.str() : item.id) + "  "
				+ std::to_string(session.dropCount) + " / " + std::to_string(have);
			if (amount.size() > 41) amount.resize(41);
			uiText(amount.c_str(), 82.0f, 117.0f, GU_RGBA(255,242,211,255));
			uiText("LEFT/RIGHT -/+1   UP/DOWN -/+10", 82.0f, 142.0f, GU_RGBA(205,184,145,255));
			uiText("CROSS DROP   CIRCLE CANCEL", 82.0f, 166.0f, GU_RGBA(205,184,145,255));
		}
	}
	sceGuEnable(GU_DEPTH_TEST);
}

std::vector<std::string> pspAlchemyIngredients(Session& session)
{
	std::vector<std::string> ids;
	for (const InventoryItem& item : session.w.inventory)
		if (item.count > 0)
			if (const Object* object = session.w.game.object(item.id))
				if (object->recType == REC_INGR)
					ids.push_back(item.id);
	return ids;
}

void drawPspAlchemy(Session& session)
{
	const std::vector<std::string> ingredients = pspAlchemyIngredients(session);
	s_alchemyFocus = ingredients.empty() ? 0 : std::max(0, std::min(s_alchemyFocus, static_cast<int>(ingredients.size()) - 1));
	s_alchemyPane = std::max(0, std::min(s_alchemyPane, 1));
	float quality[4];
	bestApparatus(session.w, quality);
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	pspDialogPanel();
	uiText("ALCHEMY", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	uiText("INGREDIENTS", 46.0f, 54.0f, s_alchemyPane == 0 ? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
	uiText("MORTAR / PESTLE", 269.0f, 54.0f, quality[0] > 0.0f ? GU_RGBA(205,184,145,255) : GU_RGBA(190,100,84,255));
	if (ingredients.empty())
		uiText("NO INGREDIENTS", 48.0f, 78.0f, GU_RGBA(205,184,145,255));
	const int first = std::max(0, s_alchemyFocus - 5);
	for (int row = first; row < static_cast<int>(ingredients.size()) && row < first + 8; ++row)
	{
		const Object* object = session.w.game.object(ingredients[row]);
		std::string label = object ? object->name.str() : ingredients[row];
		if (object)
			label += " X " + std::to_string(session.w.itemCount(ingredients[row]));
		if (std::find(session.alchemySlots.begin(), session.alchemySlots.end(), ingredients[row]) != session.alchemySlots.end())
			label = "+ " + label;
		if (label.size() > 31) label.resize(31);
		const int y = 72 + (row - first) * 17;
		if (row == s_alchemyFocus && s_alchemyPane == 0)
			pspFocusRect(40.0f, y - 2.0f, 203.0f, 16.0f);
		uiText(label.c_str(), 47.0f, y, row == s_alchemyFocus && s_alchemyPane == 0
			? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
	}
	pspDrawListScrollbar(233.0f, 70.0f, 136.0f, first, 8, static_cast<int>(ingredients.size()), 6.0f);
	uiText("CHOSEN", 260.0f, 72.0f, GU_RGBA(239,211,157,255));
	if (session.alchemySlots.empty())
		uiText("CHOOSE TWO OR MORE", 260.0f, 92.0f, GU_RGBA(150,140,120,255));
	for (size_t i = 0; i < session.alchemySlots.size() && i < 4; ++i)
	{
		const Object* object = session.w.game.object(session.alchemySlots[i]);
		std::string label = object ? object->name.str() : session.alchemySlots[i];
		if (label.size() > 25) label.resize(25);
		const int y = 91 + static_cast<int>(i) * 18;
		if (s_alchemyPane == 1 && static_cast<int>(i) == s_alchemyFocus)
			pspFocusRect(252.0f, y - 2.0f, 184.0f, 17.0f);
		uiText(label.c_str(), 260.0f, y, s_alchemyPane == 1 && static_cast<int>(i) == s_alchemyFocus
			? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
	}
	uiText("TOOLS", 260.0f, 174.0f, GU_RGBA(239,211,157,255));
	char tools[80];
	snprintf(tools, sizeof(tools), "M %.1f  A %.1f  C %.1f  R %.1f", quality[0], quality[1], quality[2], quality[3]);
	uiText(tools, 260.0f, 190.0f, GU_RGBA(205,184,145,255));
	const std::vector<Object::IngredientEffect> effects = commonEffects(session.w, session.alchemySlots);
	if (!effects.empty())
	{
		std::string effect = session.alchemyEffectKnown(0) ? session.effectLabel(effects[0].effect, effects[0].skill, effects[0].attribute) : "?";
		if (effect.size() > 26) effect.resize(26);
		uiText(effect.c_str(), 260.0f, 207.0f, GU_RGBA(205,184,145,255));
	}
	uiText("LEFT/RIGHT PANE  CROSS ADD/REMOVE", 46.0f, 224.0f, GU_RGBA(205,184,145,255));
	uiText("TRI BREW   CIRCLE BACK", 46.0f, 242.0f, GU_RGBA(205,184,145,255));
	sceGuEnable(GU_DEPTH_TEST);
}

std::vector<int> pspRechargeItems(Session& session)
{
	std::vector<int> items;
	for (size_t i = 0; i < session.w.inventory.size(); ++i)
	{
		const InventoryItem& item = session.w.inventory[i];
		const SpellDef* enchantment = session.w.enchantmentOf(item);
		if (enchantment && (enchantment->type == ENCH_USE || enchantment->type == ENCH_STRIKE)
			&& session.w.chargeOf(item) < enchantment->charge)
			items.push_back(static_cast<int>(i));
	}
	return items;
}

void drawPspRecharge(Session& session)
{
	int gem = -1;
	for (size_t i = 0; i < session.w.inventory.size(); ++i)
		if (session.w.inventory[i].soul == session.rechargeGem)
			gem = static_cast<int>(i);
	const std::vector<int> items = pspRechargeItems(session);
	s_rechargeFocus = items.empty() ? 0 : std::max(0, std::min(s_rechargeFocus, static_cast<int>(items.size()) - 1));
	if (gem < 0)
	{
		session.screen = SCR_INVENTORY;
		return;
	}
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	pspDialogPanel();
	uiText("RECHARGE ENCHANTED ITEM", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	const Object* gemObject = session.w.game.object(session.w.inventory[gem].id);
	const std::string gemLabel = (gemObject ? gemObject->name.str() : session.w.inventory[gem].id)
		+ "   SOUL " + std::to_string(session.w.soulValue(session.w.inventory[gem]));
	uiText(gemLabel.c_str(), 46.0f, 53.0f, GU_RGBA(205, 184, 145, 255));
	pspDialogRule(74.0f);
	if (items.empty())
		uiText("NOTHING NEEDS RECHARGING", 48.0f, 78.0f, GU_RGBA(205, 184, 145, 255));
	const int first = std::max(0, s_rechargeFocus - 7);
	for (int row = 0; row < 8 && first + row < static_cast<int>(items.size()); ++row)
	{
		const int index = first + row;
		const InventoryItem& item = session.w.inventory[items[index]];
		const Object* object = session.w.game.object(item.id);
		const SpellDef* enchantment = session.w.enchantmentOf(item);
		const int charge = static_cast<int>(session.w.chargeOf(item));
		const int maxCharge = enchantment ? enchantment->charge : 0;
		const int y = 78 + row * 18;
		if (index == s_rechargeFocus)
			pspFocusRect(40.0f, static_cast<float>(y - 2), 400.0f, 17.0f);
		std::string label = object ? object->name.str() : item.id;
		if (label.size() > 30) label.resize(30);
		uiText(label.c_str(), 48.0f, static_cast<float>(y), index == s_rechargeFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		const std::string chargeLabel = std::to_string(charge) + "/" + std::to_string(maxCharge);
		uiText(chargeLabel.c_str(), 390.0f, static_cast<float>(y), GU_RGBA(205, 184, 145, 255));
	}
	pspDrawListScrollbar(430.0f, 76.0f, 144.0f, first, 8, static_cast<int>(items.size()));
	uiText("UP/DOWN CHOOSE  CROSS RECHARGE  CIRCLE BACK", 46.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

std::vector<std::string> pspBookLines(const std::string& text, int maxChars = 30)
{
	std::vector<std::string> lines;
	std::string line, word;
	auto flushWord = [&]() {
		if (word.empty())
			return;
		if (!line.empty() && static_cast<int>(line.size() + word.size() + 1) > maxChars)
		{
			lines.push_back(line);
			line.clear();
		}
		if (!line.empty())
			line.push_back(' ');
		line += word;
		word.clear();
	};
	for (size_t i = 0; i < text.size(); ++i)
	{
		const char c = text[i];
		if (c == '\n')
		{
			flushWord();
			if (!line.empty())
				lines.push_back(line);
			line.clear();
		}
		else if (c == ' ' || c == '\t')
			flushWord();
		else if (c == '\x01')
			continue;
		else if (c == '[' && text.compare(i, 6, "[[img:") == 0)
		{
			flushWord();
			if (!line.empty())
			{
				lines.push_back(line);
				line.clear();
			}
			size_t end = text.find("]]", i + 6);
			if (end == std::string::npos)
				break;
			lines.push_back(text.substr(i, end + 2 - i));
			i = end + 1;
		}
		else
			word.push_back(c);
	}
	flushWord();
	if (!line.empty())
		lines.push_back(line);
	if (lines.empty())
		lines.push_back("");
	return lines;
}

const Object* pspBookObject(const Session& session)
{
	if (session.bookRef >= 0 && session.bookRef < static_cast<int>(session.w.refs.size()))
		return session.w.refs[session.bookRef].obj;
	return session.w.game.object(session.bookItem);
}

int pspBookSpreadCount(const Session& session)
{
	const Object* object = pspBookObject(session);
	if (object && object->scroll)
		return std::max(1, static_cast<int>(s_scrollLines.size()));
	const int pages = std::max(1, static_cast<int>(s_bookPages.size()));
	return (pages + 1) / 2;
}

void pspLoadBookArt(Session& session, bool scroll)
{
	const std::string key = scroll ? "scroll" : "book";
	if (s_bookArtKey == key)
		return;
	if (s_bookArtOk || s_bookArtTexture.data)
		deferredTexDelete(&s_bookArtTexture);
	s_bookArtTexture = PlatformTexture{};
	s_bookArtOk = false;
	s_bookArtKey = key;
	auto art = session.w.game.art.book.find(key);
	if (art == session.w.game.art.book.end() || art->second.file.empty() || art->second.w <= 0)
		return;
	s_bookArtRef = art->second;
	s_bookArtOk = texImportFile(&s_bookArtTexture, (s_dataRoot + "/" + art->second.file).c_str());
#if defined(MWPSP_PROFILE)
	if (s_bookArtOk)
		logf("book: art %s %dx%d (ptx %dx%d)", key.c_str(), s_bookArtRef.w, s_bookArtRef.h,
			s_bookArtTexture.width, s_bookArtTexture.height);
#endif
}

void pspLoadBookFont()
{
	if (s_bookFontTried)
		return;
	s_bookFontTried = true;
	if (!pspEnsureUiTheme())
		return;
	auto it = s_uiTheme.fonts.find("gothic");
	if (it == s_uiTheme.fonts.end() || it->second.file.empty())
		return;
	s_bookFontDef = &it->second;
	s_bookFontOk = texImportFile(&s_bookFontTexture, (s_dataRoot + "/" + it->second.file).c_str());
#if defined(MWPSP_PROFILE)
	if (s_bookFontOk)
		logf("book: font gothic %dx%d", s_bookFontTexture.width, s_bookFontTexture.height);
#endif
	if (!s_bookFontBigTried)
	{
		s_bookFontBigTried = true;
		auto big = s_uiTheme.fonts.find("gothic_big");
		if (big != s_uiTheme.fonts.end() && !big->second.file.empty())
		{
			s_bookFontBigDef = &big->second;
			s_bookFontBigOk = texImportFile(&s_bookFontBigTexture,
				(s_dataRoot + "/" + big->second.file).c_str());
#if defined(MWPSP_PROFILE)
			if (s_bookFontBigOk)
				logf("book: font gothic_big %dx%d", s_bookFontBigTexture.width, s_bookFontBigTexture.height);
#endif
		}
	}
	if (!s_daedricFontTried)
	{
		s_daedricFontTried = true;
		auto daedric = s_uiTheme.fonts.find("daedric");
		if (daedric != s_uiTheme.fonts.end() && !daedric->second.file.empty())
		{
			s_daedricFontDef = &daedric->second;
			s_daedricFontOk = texImportFile(&s_daedricFontTexture,
				(s_dataRoot + "/" + daedric->second.file).c_str());
#if defined(MWPSP_PROFILE)
			if (s_daedricFontOk)
				logf("book: font daedric %dx%d", s_daedricFontTexture.width, s_daedricFontTexture.height);
#endif
		}
	}
}

bool pspBookMarkerKey(const std::string& line, std::string& key)
{
	if (line.size() < 9 || line.compare(0, 6, "[[img:") != 0 || line.compare(line.size() - 2, 2, "]]") != 0)
		return false;
	key = line.substr(6, line.size() - 8);
	return !key.empty();
}

const PlatformTexture* pspLoadBookPicture(Session& session, const std::string& rawKey, ArtRef& artOut)
{
	artOut = ArtRef{};
	std::string key = lower(rawKey);
	if (key.rfind("bookart\\", 0) != 0)
		key = "bookart\\" + key;
	const size_t dot = key.rfind('.');
	if (dot != std::string::npos && dot > key.rfind('\\'))
		key = key.substr(0, dot) + ".dds";
	int slotIndex = -1, oldest = 0;
	for (int i = 0; i < kBookPictureSlots; ++i)
	{
		PspBookPictureSlot& slot = s_bookPictures[i];
		if (slot.key == key)
		{
			if (!slot.ok)
				return nullptr;
			slot.lastUsed = ++s_bookPictureClock;
			artOut = slot.ref;
			return &slot.texture;
		}
		if (slot.key.empty())
		{
			if (slotIndex < 0)
				slotIndex = i;
		}
		else if (slotIndex < 0 && slot.lastUsed < s_bookPictures[oldest].lastUsed)
			oldest = i;
	}
	if (slotIndex < 0)
		slotIndex = oldest;
	PspBookPictureSlot& slot = s_bookPictures[slotIndex];
	if (slot.ok || slot.texture.data)
		deferredTexDelete(&slot.texture);
	slot.texture = PlatformTexture{};
	slot.ref = ArtRef{};
	slot.ok = false;
	slot.key = key;
	slot.lastUsed = ++s_bookPictureClock;
	auto it = session.w.game.art.bookart.find(key);
	if (it == session.w.game.art.bookart.end() || it->second.file.empty() || it->second.w <= 0)
	{
		logf("book: picture %s unavailable", key.c_str());
		return nullptr;
	}
	slot.ref = it->second;
	const std::string path = s_dataRoot + "/" + it->second.file;
	slot.ok = texImportFile(&slot.texture, path.c_str());
#if defined(MWPSP_PROFILE)
	if (slot.ok)
		logf("book: picture %s %dx%d loaded", key.c_str(), slot.ref.w, slot.ref.h);
	else
		logf("book: picture %s unavailable (load failed)", key.c_str());
#endif
	if (!slot.ok)
		return nullptr;
	artOut = slot.ref;
	return &slot.texture;
}

float pspBookPictureHeight(const Session& session, const std::string& rawKey, float pageWidth, float maxHeight)
{
	std::string key = lower(rawKey);
	if (key.rfind("bookart\\", 0) != 0)
		key = "bookart\\" + key;
	const size_t dot = key.rfind('.');
	if (dot != std::string::npos && dot > key.rfind('\\'))
		key = key.substr(0, dot) + ".dds";
	auto it = session.w.game.art.bookart.find(key);
	if (it == session.w.game.art.bookart.end() || it->second.w <= 0 || it->second.h <= 0)
		return 0.0f;
	const float scale = std::min(pageWidth / it->second.w, maxHeight / it->second.h);
	return it->second.h * scale;
}

void pspDrawBookPage(Session& session, const std::string& page, float x, float y, float pageWidth, float maxHeight,
	float scale, unsigned int color, bool allowPictures)
{
	float lineY = y;
	for (size_t i = 0; i <= page.size();)
	{
		const size_t end = page.find('\n', i);
		const size_t lineEnd = end == std::string::npos ? page.size() : end;
		const std::string line = page.substr(i, lineEnd - i);
		std::string marker;
		if (pspBookMarkerKey(line, marker))
		{
			if (allowPictures)
			{
				ArtRef art{};
				const PlatformTexture* picture = pspLoadBookPicture(session, marker, art);
				if (picture && art.w > 0 && art.h > 0)
				{
					const float fit = std::min(pageWidth / art.w, maxHeight / art.h);
					const float drawW = art.w * fit, drawH = art.h * fit;
					const float px = x + (pageWidth - drawW) * 0.5f;
					sceGuEnable(GU_BLEND);
					sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
					UiPiece full = { 0, 0, static_cast<unsigned short>(art.w), static_cast<unsigned short>(art.h) };
					pspDrawUiPiece(*picture, full, px, lineY, drawW, drawH, 0xFFFFFFFFu);
					sceGuDisable(GU_BLEND);
					lineY += drawH + 2.0f;
				}
			}
		}
		else if (!line.empty())
		{
			if (s_bookFontOk && s_bookFontDef && !s_bookFontDef->glyphs.empty())
				pspThemeTextFont(s_bookFontTexture, s_bookFontDef->glyphs, line.c_str(), x, lineY, scale, color);
			else
				uiTextScaled(line.c_str(), x, lineY, scale, color);
			lineY += 11.5f * scale / 0.62f;
		}
		if (end == std::string::npos)
			break;
		i = end + 1;
	}
}

int pspScrollMaxStart(const Session& session, float pageWidth, float pictureHeight, float visibleHeight)
{
	float used = 0.0f;
	int start = 0;
	for (int i = static_cast<int>(s_scrollLines.size()) - 1; i >= 0; --i)
	{
		std::string marker;
		float cost = 11.5f;
		if (pspBookMarkerKey(s_scrollLines[i], marker))
		{
			const float h = pspBookPictureHeight(session, marker, pageWidth, pictureHeight);
			cost = h > 0.0f ? h + 2.0f : 0.0f;
		}
		if (used + cost > visibleHeight)
		{
			start = i + 1;
			break;
		}
		used += cost;
		start = i;
	}
	return s_scrollLines.empty() ? 0 : start;
}

const PlatformTexture* pspBookButtonTexture(Session& session, const char* key)
{
	for (PspBookButtonArt& button : s_bookButtonArt)
		if (std::strcmp(button.key, key) == 0)
		{
			if (!button.tried)
			{
				button.tried = true;
				auto it = session.w.game.art.book.find(key);
				if (it != session.w.game.art.book.end() && !it->second.file.empty())
				{
					button.ok = texImportFile(&button.texture, (s_dataRoot + "/" + it->second.file).c_str());
#if defined(MWPSP_PROFILE)
					if (button.ok)
						logf("book: button %s %dx%d loaded", key, it->second.w, it->second.h);
#endif
				}
			}
			return button.ok ? &button.texture : nullptr;
		}
	return nullptr;
}

void pspDrawBookButton(Session& session, const char* key, float cx, float cy, float bw)
{
	const PlatformTexture* texture = pspBookButtonTexture(session, key);
	if (!texture)
		return;
	const float bh = bw * 0.5f;
	const UiPiece full = { 0, 0, 64, 32 };
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	pspDrawUiPiece(*texture, full, cx - bw * 0.5f, cy - bh * 0.5f, bw, bh, 0xFFFFFFFFu);
	sceGuDisable(GU_BLEND);
}

void drawPspBook(Session& session)
{
	const Object* object = pspBookObject(session);
	if (!object)
	{
		session.closeScreen();
		return;
	}
	const bool scroll = object->scroll;
	const std::string key = object->id.str() + ":" + std::to_string(session.bookRef);
	if (key != s_bookKey)
	{
		session.readBook(object);
		s_bookKey = key;
		s_bookText = dialogueSubstitute(session.w, object->text.str(), session.bookRef);
		const int lineChars = scroll ? 40 : 32;
		const int pageLines = scroll ? 14 : 18;
		const float pageWidth = scroll ? 270.0f : 152.0f;
		const float pictureHeight = scroll ? 90.0f : 82.0f;
		s_bookPages.clear();
		s_scrollLines.clear();
		const std::vector<std::string> lines = pspBookLines(s_bookText, lineChars);
		if (scroll)
			s_scrollLines = lines;
		else
		{
			std::string page;
			int used = 0;
			for (const std::string& line : lines)
			{
				std::string marker;
				float cost = 1.0f;
				if (pspBookMarkerKey(line, marker))
				{
					const float height = pspBookPictureHeight(session, marker, pageWidth, pictureHeight);
					if (height <= 0.0f)
						continue;
					cost = std::ceil(height / 11.5f) + 1.0f;
				}
				if (used > 0 && used + static_cast<int>(cost) > pageLines)
				{
					s_bookPages.push_back(page);
					page.clear();
					used = 0;
				}
				if (!page.empty())
					page.push_back('\n');
				page += line;
				used += static_cast<int>(cost);
				if (used >= pageLines && !page.empty())
				{
					s_bookPages.push_back(page);
					page.clear();
					used = 0;
				}
			}
			if (!page.empty())
				s_bookPages.push_back(page);
		}
		session.bookSpread = 0;
	}
	if (!scroll && s_bookPages.empty())
		s_bookPages.push_back("");
	if (scroll && s_scrollLines.empty())
		s_scrollLines.push_back("");
	const int pages = scroll ? static_cast<int>(s_scrollLines.size()) : static_cast<int>(s_bookPages.size());
	const int spreads = pspBookSpreadCount(session);
	session.bookSpread = std::max(0, std::min(session.bookSpread, spreads - 1));
	const int scrollMaxStart = scroll ? pspScrollMaxStart(session, 270.0f, 90.0f, 160.0f) : 0;
	if (scroll)
		session.bookSpread = std::max(0, std::min(session.bookSpread, scrollMaxStart));
	const std::string title = object->name.str();
	pspLoadBookArt(session, scroll);
	pspLoadBookFont();
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	if (s_bookArtOk && s_bookArtRef.w > 0)
	{
		// The original reading window: the open book (two pages) or the rolled scroll, with the text on the parchment.
		const bool twoPage = !scroll;
		const float ax = twoPage ? 46.0f : 72.0f, ay = twoPage ? 4.0f : 20.0f;
		const float aw = twoPage ? 388.0f : 336.0f, ah = twoPage ? 264.0f : 243.6f;
		UiPiece full = { 0, 0, static_cast<unsigned short>(s_bookArtRef.w),
			static_cast<unsigned short>(s_bookArtRef.h) };
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		pspDrawUiPiece(s_bookArtTexture, full, ax, ay, aw, ah, 0xFFFFFFFFu);
		sceGuDisable(GU_BLEND);
		const unsigned int ink = GU_RGBA(49, 37, 24, 255);
		const unsigned int gold = GU_RGBA(239, 211, 157, 255);
		if (twoPage)
			uiRect(ax, 0.0f, aw, 18.0f, GU_RGBA(18, 14, 10, 205));
		float titleScale = 0.62f;
		float titleWidth = pspUiTextWidthScaled(title.c_str(), titleScale);
		if (titleWidth > aw - 20.0f && !title.empty())
		{
			titleScale = (aw - 20.0f) / pspUiTextWidth(title.c_str());
			titleWidth = pspUiTextWidthScaled(title.c_str(), titleScale);
		}
		uiTextScaled(title.c_str(), ax + (aw - titleWidth) * 0.5f, scroll ? 3.0f : 6.0f, titleScale, gold);
		const float pageY = ay + (twoPage ? 22.0f : 42.0f);
		const float pageWidth = twoPage ? 152.0f : 270.0f;
		const float pictureHeight = twoPage ? 82.0f : 90.0f;
		if (twoPage)
		{
			pspDrawBookPage(session, s_bookPages[session.bookSpread * 2], ax + 28.0f, pageY, pageWidth,
				pictureHeight, 0.62f, ink, true);
			const int rightPage = session.bookSpread * 2 + 1;
			if (rightPage < pages)
				pspDrawBookPage(session, s_bookPages[rightPage], ax + 204.0f, pageY, pageWidth,
					pictureHeight, 0.62f, ink, true);
		}
		else
		{
			// Scrolls scroll line by line continuously (3DS uiTextBoxPictures): draw the lines from the top offset
			// until the parchment text area is full, then the proportional scrollbar.
			float lineY = pageY;
			for (size_t i = static_cast<size_t>(session.bookSpread); i < s_scrollLines.size(); ++i)
			{
				const std::string& line = s_scrollLines[i];
				std::string marker;
				if (pspBookMarkerKey(line, marker))
				{
					ArtRef art{};
					const PlatformTexture* picture = pspLoadBookPicture(session, marker, art);
					if (picture && art.w > 0 && art.h > 0)
					{
						const float fit = std::min(pageWidth / art.w, pictureHeight / art.h);
						const float drawW = art.w * fit, drawH = art.h * fit;
						const float px = ax + 34.0f + (pageWidth - drawW) * 0.5f;
						sceGuEnable(GU_BLEND);
						sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
						UiPiece pic = { 0, 0, static_cast<unsigned short>(art.w), static_cast<unsigned short>(art.h) };
						pspDrawUiPiece(*picture, pic, px, lineY, drawW, drawH, 0xFFFFFFFFu);
						sceGuDisable(GU_BLEND);
						lineY += drawH + 2.0f;
					}
				}
				else if (!line.empty())
				{
					if (s_bookFontOk && s_bookFontDef && !s_bookFontDef->glyphs.empty())
						pspThemeTextFont(s_bookFontTexture, s_bookFontDef->glyphs, line.c_str(), ax + 34.0f,
							lineY, 0.62f, ink);
					else
						uiTextScaled(line.c_str(), ax + 34.0f, lineY, 0.62f, ink);
					lineY += 11.5f;
				}
				if (lineY > pageY + 160.0f)
					break;
			}
			pspDrawListScrollbar(ax + aw - 16.0f, pageY, 160.0f, session.bookSpread, 14,
				static_cast<int>(s_scrollLines.size()), 7.0f);
		}
		const bool canTake = session.bookRef >= 0 && session.bookRef < static_cast<int>(session.w.refs.size())
			&& session.w.refs[session.bookRef].visible();
		if (twoPage)
		{
			// Page numbers under the two pages and the original Take/Close/Prev/Next button art on the book's
			// bottom edge; the labels/actions stay on Cross/Circle/L/R.
			char number[32];
			std::snprintf(number, sizeof(number), "%d", session.bookSpread * 2 + 1);
			uiTextScaled(number, ax + aw * 0.25f - pspUiTextWidthScaled(number, 0.55f) * 0.5f,
				ay + ah - 34.0f, 0.55f, ink);
			if (session.bookSpread * 2 + 1 < pages)
			{
				std::snprintf(number, sizeof(number), "%d", session.bookSpread * 2 + 2);
				uiTextScaled(number, ax + aw * 0.75f - pspUiTextWidthScaled(number, 0.55f) * 0.5f,
					ay + ah - 34.0f, 0.55f, ink);
			}
			const float by = ay + ah * (374.0f / 398.0f);
			const float bw = aw * 0.15f;
			if (canTake)
				pspDrawBookButton(session, s_bookPressedButton == 2 ? "take_pressed" : "take_over",
					ax + aw * (72.0f / 584.0f), by, bw);
			pspDrawBookButton(session, s_bookPressedButton == 3 ? "close_pressed" : "close_idle",
				ax + aw * (512.0f / 584.0f), by, bw);
			if (session.bookSpread > 0)
				pspDrawBookButton(session, s_bookPressedButton == 0 ? "prev_pressed" : "prev_idle",
					ax + aw * (229.0f / 584.0f), by, bw);
			if ((session.bookSpread + 1) * 2 < pages)
				pspDrawBookButton(session, s_bookPressedButton == 1 ? "next_pressed" : "next_idle",
					ax + aw * (354.0f / 584.0f), by, bw);
		}
		else
		{
			const float bw = aw * 0.15f;
			if (canTake)
				pspDrawBookButton(session, s_bookPressedButton == 2 ? "take_pressed" : "take_over",
					ax + aw * (47.5f / 320.0f), ay + ah * (30.0f / 372.0f), bw);
			pspDrawBookButton(session, s_bookPressedButton == 3 ? "close_pressed" : "close_idle",
				ax + aw * (290.0f / 320.0f), ay + ah * (36.0f / 372.0f), bw);
		}
	}
	else
	{
		// Fallback for an old package without the reading art: the plain parchment panel.
		uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(54, 43, 29, 255));
		uiRect(38.0f, 30.0f, 404.0f, 204.0f, GU_RGBA(219, 199, 157, 255));
		std::string shownTitle = title.size() > 32 ? title.substr(0, 32) : title;
		uiText(shownTitle.c_str(), 52.0f, 43.0f, GU_RGBA(52, 40, 26, 255));
		float y = 67.0f;
		if (scroll)
		{
			for (size_t i = static_cast<size_t>(session.bookSpread); i < s_scrollLines.size() && y < 190.0f; ++i)
			{
				std::string marker;
				if (!pspBookMarkerKey(s_scrollLines[i], marker) && !s_scrollLines[i].empty())
				{
					uiText(s_scrollLines[i].c_str(), 52.0f, y, GU_RGBA(39, 31, 23, 255));
					y += 13.0f;
				}
			}
		}
		else
		{
			const int pageIndex = session.bookSpread * 2;
			const std::string& page = s_bookPages[std::min(pageIndex, pages - 1)];
			for (size_t i = 0; i < page.size();)
			{
				size_t end = page.find('\n', i);
				if (end == std::string::npos)
					end = page.size();
				const std::string rawLine = page.substr(i, end - i);
				std::string marker;
				if (!pspBookMarkerKey(rawLine, marker) && !rawLine.empty())
				{
					char line[64];
					const size_t length = std::min(sizeof(line) - 1, rawLine.size());
					std::memcpy(line, rawLine.data(), length);
					line[length] = '\0';
					uiText(line, 52.0f, y, GU_RGBA(39, 31, 23, 255));
					y += 13.0f;
				}
				i = end + 1;
			}
		}
		char pageNumber[32];
		std::snprintf(pageNumber, sizeof(pageNumber), "%d OF %d", session.bookSpread + 1, spreads);
		uiText(pageNumber, 52.0f, 210.0f, GU_RGBA(52, 40, 26, 255));
		uiText("LEFT RIGHT TURN CIRCLE CLOSE", 52.0f, 232.0f, GU_RGBA(205, 184, 145, 255));
	}
	sceGuEnable(GU_DEPTH_TEST);
}

struct PspJournalQuestLine { const char* name; const char* prefixes; };
const PspJournalQuestLine kPspJournalQuestLines[] = {
	{ "Main Quest", "a1_ a2_ b1_ b2_ b2a b2b b2c b3_ b4_ b5_ b6_ b7_ b8_ c0_ c2_ c3_ cx_" },
	{ "Blades", "blades_" }, { "Fighters Guild", "fg_" }, { "Mages Guild", "mg_" }, { "Thieves Guild", "tg_" },
	{ "Morag Tong", "mt_" }, { "Imperial Legion", "il_" }, { "Imperial Cult", "ic" }, { "Tribunal Temple", "tt_" },
	{ "House Hlaalu", "hh_" }, { "House Redoran", "hr_" }, { "House Telvanni", "ht_" }, { "Daedric Quests", "da_" },
	{ "Vampires", "va_" }, { "Tribunal", "tr_ tr0" }, { "Mournhold", "ms_ merc_" },
	{ "Bloodmoon", "bm_" }, { "Raven Rock", "co_ colony_" }, { "Other", "" }
};

int pspJournalQuestLine(const std::string& rawQuest)
{
	const std::string quest = lower(rawQuest);
	const int lineCount = static_cast<int>(sizeof(kPspJournalQuestLines) / sizeof(kPspJournalQuestLines[0]));
	for (int i = 0; i < lineCount - 1; ++i)
	{
		const char* prefix = kPspJournalQuestLines[i].prefixes;
		while (*prefix)
		{
			const char* end = std::strchr(prefix, ' ');
			const size_t length = end ? static_cast<size_t>(end - prefix) : std::strlen(prefix);
			if (quest.compare(0, length, prefix, length) == 0
				&& (length != 2 || (quest.size() > 2 && (std::isdigit(static_cast<unsigned char>(quest[2])) || quest[2] == '_'))))
				return i;
			prefix += length;
			while (*prefix == ' ') ++prefix;
		}
	}
	return lineCount - 1;
}

const std::vector<int>& pspJournalEntries(Session& session, int category, std::vector<int>* categoryCounts = nullptr)
{
	const int lineCount = static_cast<int>(sizeof(kPspJournalQuestLines) / sizeof(kPspJournalQuestLines[0]));
	const std::string key = std::to_string(category) + "|" + std::to_string(session.w.journal.size()) + "|" + session.journalSearch;
	if (key != s_journalEntriesCacheKey)
	{
		s_journalEntriesCacheKey = key;
		s_journalEntriesCache.clear();
		s_journalCategoryCountsCache.assign(lineCount + 1, 0);
		for (int index = static_cast<int>(session.w.journal.size()) - 1; index >= 0; --index)
		{
			const JournalLine& entry = session.w.journal[index];
			if (!session.journalSearch.empty())
			{
				std::string searchable = entry.text;
				auto title = session.w.game.journals.find(entry.quest);
				if (title != session.w.game.journals.end())
					searchable += " " + title->second.title;
				searchable = lower(dialogueSubstitute(session.w, searchable, -1));
				if (searchable.find(lower(session.journalSearch)) == std::string::npos)
					continue;
			}
			const int line = pspJournalQuestLine(entry.quest);
			++s_journalCategoryCountsCache[0];
			++s_journalCategoryCountsCache[line + 1];
			if (category == 0 || category == line + 1)
				s_journalEntriesCache.push_back(index);
		}
	}
	if (categoryCounts)
		*categoryCounts = s_journalCategoryCountsCache;
	return s_journalEntriesCache;
}

std::vector<std::string> pspJournalTopics(const Session& session)
{
	std::vector<std::string> topics;
	const std::string needle = lower(session.journalSearch);
	for (const auto& topic : session.w.topicLog)
		if (needle.empty() || lower(topic.first).find(needle) != std::string::npos)
			topics.push_back(topic.first);
	return topics;
}

const std::vector<std::string>& pspJournalEntryLinks(Session& session, int entryIndex)
{
	if (entryIndex == s_journalLinkCacheEntry && session.w.topicLog.size() == s_journalLinkCacheTopicCount)
		return s_journalLinksCache;
	s_journalLinkCacheEntry = entryIndex;
	s_journalLinkCacheTopicCount = session.w.topicLog.size();
	std::vector<std::string> names, keys, ids;
	s_journalLinksCache.clear();
	for (const auto& topic : session.w.topicLog)
	{
		names.push_back(topic.first);
		keys.push_back(lower(session.w.game.topicKeyword(topic.first)));
		ids.push_back(lower(topic.first));
	}
	if (entryIndex < 0 || entryIndex >= static_cast<int>(session.w.journal.size()) || names.empty())
		return s_journalLinksCache;
	const JournalLine& entry = session.w.journal[entryIndex];
	std::string raw;
	auto title = session.w.game.journals.find(entry.quest);
	if (title != session.w.game.journals.end())
		raw = title->second.title + "\n";
	raw += dialogueSubstitute(session.w, entry.text, -1);
	const HyperText parsed = dialogueHyperText(session.w.game, raw, keys, ids);
	for (const KeywordMatch& link : parsed.links)
		if (link.keyword >= 0 && link.keyword < static_cast<int>(names.size())
			&& std::find(s_journalLinksCache.begin(), s_journalLinksCache.end(), names[link.keyword]) == s_journalLinksCache.end())
			s_journalLinksCache.push_back(names[link.keyword]);
	return s_journalLinksCache;
}

void drawPspJournal(Session& session)
{
	const bool topics = s_journalTab != 0;
	const std::vector<std::string> topicNames = topics ? pspJournalTopics(session) : std::vector<std::string>();
	std::vector<int> categoryCounts;
	const std::vector<int> emptyEntries;
	const std::vector<int>& entries = topics ? emptyEntries : pspJournalEntries(session, s_journalCategory, &categoryCounts);
	const int count = topics ? static_cast<int>(topicNames.size()) : static_cast<int>(entries.size());
	if (count == 0)
		s_journalFocus = s_journalScroll = 0;
	else
		s_journalFocus = std::max(0, std::min(s_journalFocus, count - 1));
	const int current = count > 0 ? (topics ? s_journalFocus : entries[s_journalFocus]) : -1;
	const std::vector<std::string> emptyLinks;
	const std::vector<std::string>& entryLinks = !topics && current >= 0 ? pspJournalEntryLinks(session, current) : emptyLinks;
	if (s_journalLinkFocus >= static_cast<int>(entryLinks.size()))
		s_journalLinkFocus = 0;
	const int cacheKey = topics ? -current - (s_journalTopicOpen ? 1000 : 2) : current;
	if (cacheKey != s_journalCurrent)
	{
		s_journalCurrent = cacheKey;
		s_journalText.clear();
		s_journalTitle.clear();
		s_journalLines.clear();
		s_journalScroll = 0;
		if (current >= 0)
		{
			if (topics && s_journalTopicOpen)
			{
				auto it = session.w.topicLog.find(topicNames[current]);
				s_journalTitle = topicNames[current];
				if (it != session.w.topicLog.end()) for (const std::string& line : it->second)
				{
					if (!s_journalText.empty()) s_journalText.push_back('\n');
					s_journalText += line;
				}
			}
			else if (!topics)
			{
				const JournalLine& entry = session.w.journal[current];
				auto it = session.w.game.journals.find(entry.quest);
				s_journalTitle = it != session.w.game.journals.end() && !it->second.title.empty()
					? it->second.title : entry.quest;
				s_journalText = dialogueSubstitute(session.w, entry.text, -1);
			}
			s_journalLines = pspBookLines(s_journalText);
		}
	}
	s_journalScroll = std::max(0, std::min(s_journalScroll, std::max(0, static_cast<int>(s_journalLines.size()) - 10)));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	pspDialogPanel();
	if (topics)
		uiText("JOURNAL TOPICS", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	else
	{
		std::string title = std::string("ENTRIES: ") + (s_journalCategory == 0 ? "ALL QUESTS" : kPspJournalQuestLines[s_journalCategory - 1].name);
		if (title.size() > 35) title.resize(35);
		uiText(title.c_str(), 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
		if (!session.journalSearch.empty())
		{
			std::string search = "FIND " + session.journalSearch;
			if (search.size() > 16) search.resize(16);
			uiText(search.c_str(), 307.0f, 35.0f, GU_RGBA(185,143,78,255));
		}
		char total[24];
		snprintf(total, sizeof(total), "%d", categoryCounts.empty() ? 0 : categoryCounts[s_journalCategory]);
		uiText(total, 440.0f, 35.0f, GU_RGBA(205,184,145,255));
	}
	if (topics && !s_journalTopicOpen)
	{
		s_journalListScroll = std::max(0, std::min(s_journalListScroll, std::max(0, count - 10)));
		if (count == 0)
			uiText("NO TOPICS RECORDED", 46.0f, 66.0f, GU_RGBA(205,184,145,255));
		for (int i = s_journalListScroll; i < count && i < s_journalListScroll + 10; ++i)
		{
			const float y = 62.0f + (i - s_journalListScroll) * 17.0f;
			if (i == s_journalFocus)
				pspFocusRect(40.0f, y - 2.0f, 400.0f, 16.0f);
			std::string title = topicNames[i];
			if (title.size() > 45) title.resize(45);
			uiText(title.c_str(), 48.0f, y, i == s_journalFocus
				? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
		}
		pspDrawListScrollbar(432.0f, 60.0f, 170.0f, s_journalListScroll, 10, count, 6.0f);
	}
	else if (current < 0)
		uiText(topics ? "NO TOPICS RECORDED" : "NO QUEST ENTRIES", 46.0f, 66.0f, GU_RGBA(205, 184, 145, 255));
	else
	{
		pspGothicBigTextScaled(s_journalTitle.c_str(), 46.0f, 58.0f, 0.78f, GU_RGBA(239, 211, 157, 255));
		if (!topics && !entryLinks.empty())
		{
			std::string link = "LINK: " + entryLinks[s_journalLinkFocus];
			if (link.size() > 41) link.resize(41);
			uiText(link.c_str(), 46.0f, 72.0f, GU_RGBA(185,143,78,255));
		}
		// The entry/topic text sits on the original scroll parchment page when converted, dark ink on it; the old
		// dark-panel/light-text layout remains the fallback.
		bool parchment = false;
		pspLoadBookArt(session, true);
		if (s_bookArtOk && s_bookArtTexture.data)
		{
			const float pageY = entryLinks.empty() ? 77.0f : 84.0f;
			sceGuEnable(GU_BLEND);
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
			const UiPiece page = { 24, 32, 208, 132 };
			pspDrawUiPiece(s_bookArtTexture, page, 38.0f, pageY, 398.0f, 134.0f, 0xFFFFFFFFu);
			sceGuDisable(GU_BLEND);
			parchment = true;
#if defined(MWPSP_PROFILE)
			static bool loggedJournalParchment;
			if (!loggedJournalParchment)
			{
				logf("journal: parchment entry page (scroll %dx%d)", s_bookArtTexture.width,
					s_bookArtTexture.height);
				loggedJournalParchment = true;
			}
#endif
		}
		const unsigned int journalInk = parchment ? GU_RGBA(38, 27, 16, 255) : GU_RGBA(239, 232, 215, 255);
		for (int i = s_journalScroll; i < static_cast<int>(s_journalLines.size()) && i < s_journalScroll + 10; ++i)
		{
			const float y = (entryLinks.empty() ? 81.0f : 88.0f) + (i - s_journalScroll) * 12.0f;
			pspGothicTextScaled(s_journalLines[i].c_str(), 46.0f, y, 0.62f, journalInk);
		}
		pspDrawListScrollbar(432.0f, entryLinks.empty() ? 79.0f : 86.0f, 120.0f, s_journalScroll, 10,
			static_cast<int>(s_journalLines.size()), 6.0f);
		char entryNo[32];
			snprintf(entryNo, sizeof(entryNo), topics ? "TOPIC %d OF %d" : "ENTRY %d OF %d",
				s_journalFocus + 1, count);
		uiText(entryNo, 322.0f, 35.0f, GU_RGBA(205, 184, 145, 255));
	}
	uiText(topics && !s_journalTopicOpen ? "UP DOWN BROWSE CROSS OPEN" : topics ? "L R SCROLL TEXT" : "LEFT RIGHT QUESTLINE UP DOWN ENTRY", 46.0f, 224.0f, GU_RGBA(205, 184, 145, 255));
	uiText(topics && s_journalTopicOpen ? "CIRCLE BACK TRIANGLE TAB" : !topics && !entryLinks.empty() ? "SQUARE LINK CROSS OPEN" : "SELECT SEARCH  TRIANGLE TAB  CIRCLE BACK", 46.0f, 242.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void acceptPspInventoryChoice(Session& session, bool drop, bool enchant = false, bool recharge = false)
{
	const std::vector<int> rows = pspInventoryRows(session);
	if (s_inventoryFocus < 0 || s_inventoryFocus >= static_cast<int>(rows.size()))
		return;
	const int index = rows[s_inventoryFocus];
	const InventoryItem item = session.w.inventory[index];
	const Object* object = session.w.game.object(item.id);
	if (recharge)
	{
		if (!item.soul.empty())
		{
			session.rechargeGem = item.soul;
			session.list2 = UiList();
			s_rechargeFocus = 0;
			session.screen = SCR_RECHARGE;
			session.playSound(-1, "Menu Click");
		}
		return;
	}
	if (enchant)
	{
		if (!item.soul.empty())
		{
			session.openEnchanting(-1);
			session.playSound(-1, "Menu Click");
		}
		return;
	}
	if (drop)
	{
		if (item.count > 1)
		{
			session.dropCount = item.count;
			session.dropCounting = true;
		}
		else
			session.dropFromInventory(index, 1);
		return;
	}
	if (!object)
		return;
	if (object->recType == REC_APPA)
	{
		session.alchemySlots.clear();
		s_alchemyFocus = 0;
		s_alchemyPane = 0;
		session.screen = SCR_ALCHEMY;
		session.playSound(-1, "Menu Click");
		return;
	}
	if (object->recType == REC_REPA)
	{
		s_repairFocus = 0;
		session.openRepair(-1, index);
		session.playSound(-1, "Menu Click");
		return;
	}
	if (object->recType == REC_BOOK)
	{
		if (session.readRefused())
			return;
		if (float* skip = session.w.itemScriptLocal(item.id, "pcskipequip"); skip && *skip == 1.0f)
		{
			session.w.setItemScriptLocal(item.id, "onpcequip", 1.0f);
			return;
		}
		session.bookItem = item.id;
		session.bookRef = -1;
		s_bookText.clear();
		s_bookKey.clear();
		s_bookPages.clear();
	s_scrollLines.clear();
		session.openScreen(SCR_BOOK);
		session.bookFromItems = true;
		session.playSound(-1, object->scroll ? "scroll" : "Book Open");
		return;
	}
	if (object->recType == REC_WEAP || object->recType == REC_ARMO || object->recType == REC_CLOT
		|| object->recType == REC_LIGH || object->recType == REC_LOCK || object->recType == REC_PROB
		|| object->recType == REC_REPA)
	{
		if (item.equipped)
		{
			session.w.inventory[index].equipped = false;
			session.w.refreshStats();
		}
		else
			session.equipItem(index);
	}
	else if ((object->recType == REC_ALCH || object->recType == REC_INGR) && !object->effects.empty())
		session.consume(item.id);
}

void acceptChargenChoice(Session& session)
{
	const std::vector<std::string> rows = pspChargenRows(session);
	if (s_chargenFocus < 0 || s_chargenFocus >= static_cast<int>(rows.size()))
		return;
	switch (session.screen)
	{
	case SCR_CLASS_METHOD:
		if (s_chargenFocus == 0)
		{
			if (session.w.game.quiz.empty())
			{
				session.pickedClass = "Warrior";
				session.openScreen(SCR_CLASS_RESULT);
			}
			else
			{
				session.quizIndex = 0;
				session.quizCounts[0] = session.quizCounts[1] = session.quizCounts[2] = 0;
				session.openScreen(SCR_CLASS_QUIZ);
			}
		}
		else if (s_chargenFocus == 1)
			session.openScreen(SCR_CLASS_LIST);
		else
		{
			ensurePspClassDraft(session);
			s_classField = PSP_CF_NAME;
			s_classPicking = -1;
			s_classTextTarget = -1;
			session.openScreen(SCR_CLASS_CREATE);
		}
		return;
	case SCR_CLASS_QUIZ:
		if (session.quizIndex < 0 || session.quizIndex >= static_cast<int>(session.w.game.quiz.size())
			|| s_chargenFocus < 0 || s_chargenFocus >= 3)
			return;
		++session.quizCounts[s_chargenFocus];
		++session.quizIndex;
		if (session.quizIndex >= static_cast<int>(session.w.game.quiz.size()))
		{
			session.pickedClass = generatedClass(session.quizCounts);
			session.openScreen(SCR_CLASS_RESULT);
		}
		else
			s_chargenFocus = 0;
		return;
	case SCR_CLASS_RESULT:
		if (s_chargenFocus == 0)
			session.openScreen(SCR_CLASS_METHOD);
		else
		{
			for (const ClassDef& cls : session.w.game.classes)
				if (cls.id == session.pickedClass)
				{
					session.w.stats.cls = cls.id;
					session.w.recomputeStats();
					session.closeScreen();
					break;
				}
		}
		return;
	case SCR_CLASS_LIST:
		for (const ClassDef& cls : session.w.game.classes)
			if (cls.playable && cls.name == rows[s_chargenFocus])
			{
				session.w.stats.cls = cls.id;
				session.w.recomputeStats();
				pspLogf("chargen: class %s", cls.id.c_str());
				session.closeScreen();
				return;
			}
		break;
	case SCR_BIRTH:
		if (static_cast<size_t>(s_chargenFocus) < session.w.game.birthsigns.size())
		{
			const BirthDef& sign = session.w.game.birthsigns[s_chargenFocus];
			session.w.stats.birthsign = sign.id;
			session.w.recomputeStats();
			pspLogf("chargen: birthsign %s", sign.id.c_str());
			session.closeScreen();
		}
		break;
	case SCR_REVIEW:
		session.givePlayerStartSpells();
		pspLogf("chargen: review accepted");
		session.closeScreen();
		break;
	default:
		break;
	}
}

// Session::hudEffects lives in mwgui/hud.cpp (the 3DS GUI, not linked on PSP): the same merge of the cast effects and
// the shown ability/worn-enchantment effects, for the HUD's icon row.
static void pspHudEffects(const World& w, std::vector<ActiveEffect>& shown)
{
	shown.clear();
	auto add = [&](const ActiveEffect& e, float remaining) {
		for (ActiveEffect& sh : shown)
			if (sh.effect == e.effect && sh.attribute == e.attribute && sh.skill == e.skill)
			{
				sh.magnitude += e.magnitude;
				sh.remaining = fmaxf(sh.remaining, remaining);
				return;
			}
		ActiveEffect one = e;
		one.remaining = remaining;
		shown.push_back(one);
	};
	for (const ActiveEffect& e : w.effects)
		add(e, e.remaining);
	for (const ActiveEffect& e : w.abilitiesShown)
		add(e, 1e9f);
}

#if !MWPSP_NO_MINIMAP
void pspDrawUiPieceRotated(const PlatformTexture& texture, const UiPiece& piece, float cx, float cy, float size,
	float angle, unsigned int tint)
{
	if (!texture.data || !piece.w || !piece.h)
		return;
	const float h = size * 0.5f;
	const float c = std::cos(angle), s = std::sin(angle);
	const float local[4][2] = { { -h, -h }, { h, -h }, { h, h }, { -h, h } };
	float x[4], y[4];
	for (int k = 0; k < 4; ++k)
	{
		x[k] = cx + local[k][0] * c - local[k][1] * s;
		y[k] = cy + local[k][0] * s + local[k][1] * c;
	}
	const float u0 = static_cast<float>(piece.x), v0 = static_cast<float>(piece.y);
	const float u1 = static_cast<float>(piece.x + piece.w), v1 = static_cast<float>(piece.y + piece.h);
	pspBindUiTexture(texture);
	pspReserveDrawList(sizeof(UiTexVertex) * 6 + 64);
	UiTexVertex* v = static_cast<UiTexVertex*>(sceGuGetMemory(sizeof(UiTexVertex) * 6));
	const UiTexVertex points[6] = {
		{ u0, v0, tint, x[0], y[0], 0.0f }, { u1, v0, tint, x[1], y[1], 0.0f },
		{ u0, v1, tint, x[3], y[3], 0.0f }, { u1, v0, tint, x[1], y[1], 0.0f },
		{ u1, v1, tint, x[2], y[2], 0.0f }, { u0, v1, tint, x[3], y[3], 0.0f } };
	std::copy(points, points + 6, v);
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
		6, nullptr, v);
	sceGuDisable(GU_BLEND);
	sceGuDisable(GU_TEXTURE_2D);
}
#endif

// The HUD minimap cache: see pspRenderLocalMapCache in cell_renderer.cpp. The anchor covers 2048 world units (16
// world units per texel, close to the 65 px box's 1024-unit view); the HUD box shows 1024 around the player, so the
// player may wander 480 units from the anchor before re-centring (a 512-unit half-margin keeps the view covered).
constexpr float s_minimapCacheExtent = 2048.0f;
constexpr float s_minimapCacheSlack = 480.0f;
PlatformTexture s_minimapCacheTexture{};
alignas(16) std::uint16_t s_minimapCachePixels[kPspMinimapCacheSize * kPspMinimapCacheSize];
const Cell* s_minimapAnchorCell;
std::uint32_t s_minimapAnchorSerial;
bool s_minimapAnchorValid;
float s_minimapAnchorX = 0.0f, s_minimapAnchorY = 0.0f;
bool s_minimapCacheValid = false;
// The GE render to the VRAM target happens in one frame; its read-back into the main-RAM texture waits for the next
// frame (after the frame's swap, when the emulator's framebuffer download has reached VRAM; on hardware the GE has
// already written EDRAM and the same one-frame delay is harmless).
bool s_minimapCachePending = false;
float s_minimapPendingX = 0.0f, s_minimapPendingY = 0.0f;
unsigned int s_minimapRenderUs = 0;
unsigned int s_minimapCacheRenders = 0;

void pspResetMinimapCache()
{
	s_minimapAnchorCell = nullptr;
	s_minimapAnchorValid = false;
	s_minimapCacheValid = false;
	s_minimapCachePending = false;
}

void pspRefreshMinimapCache(World& world)
{
	// Finish the previous frame's render: the framebuffer target has been swapped out and its pixels are in VRAM.
	if (s_minimapCachePending)
	{
		// CPU reads of EDRAM use the uncached shortcut (0x40000000 | sceGeEdramGetAddr() + offset; the GE buffers
		// use offsets relative to EDRAM start). The cached alias can hand back stale lines.
		const volatile std::uint32_t* vram =
			(const volatile std::uint32_t*)(0x40000000u | (0x04000000u + kPspMinimapCacheVramOffset));
		std::uint32_t* pixels = reinterpret_cast<std::uint32_t*>(s_minimapCachePixels);
		const int words = kPspMinimapCacheSize * kPspMinimapCacheSize / 2;
		for (int i = 0; i < words; ++i)
			pixels[i] = vram[i];
		sceKernelDcacheWritebackRange(s_minimapCachePixels, sizeof(s_minimapCachePixels));
#if defined(MWPSP_PROFILE)
#endif
		s_minimapCacheTexture = PlatformTexture{};
		s_minimapCacheTexture.data = s_minimapCachePixels;
		s_minimapCacheTexture.width = kPspMinimapCacheSize;
		s_minimapCacheTexture.height = kPspMinimapCacheSize;
		s_minimapCacheTexture.stride = kPspMinimapCacheSize;
		s_minimapCacheTexture.format = GU_PSM_4444;
		s_minimapCacheTexture.ownsData = false;
		s_minimapCacheTexture.swizzled = false;
		s_minimapAnchorX = s_minimapPendingX;
		s_minimapAnchorY = s_minimapPendingY;
		s_minimapAnchorCell = &world.here();
		s_minimapAnchorSerial = static_cast<std::uint32_t>(world.here().renderSerial);
		s_minimapAnchorValid = world.current >= 0;
		s_minimapCacheValid = true;
		s_minimapCachePending = false;
#if defined(MWPSP_PROFILE)
		static int loggedCacheRenders;
		if (loggedCacheRenders < 4)
		{
			logf("hud: minimap cache render %dx%d: %.2f ms, render %u", kPspMinimapCacheSize,
				kPspMinimapCacheSize, s_minimapRenderUs / 1000.0f, s_minimapCacheRenders);
			++loggedCacheRenders;
		}
#endif
	}
	if (world.current < 0)
	{
		s_minimapCacheValid = false;
		return;
	}
	const Cell& cell = world.here();
	const float px = world.player.feet[0], py = world.player.feet[1];
	const bool valid = s_minimapCacheValid && s_minimapAnchorValid && s_minimapAnchorCell == &cell
		&& s_minimapAnchorSerial == static_cast<std::uint32_t>(cell.renderSerial)
		&& std::fabs(px - s_minimapAnchorX) <= s_minimapCacheSlack
		&& std::fabs(py - s_minimapAnchorY) <= s_minimapCacheSlack;
	if (valid)
		return;
	// Snap the anchor to a slack-sized grid: crossing the threshold re-centres once, not on every step.
	s_minimapPendingX = std::floor(px / s_minimapCacheSlack) * s_minimapCacheSlack;
	s_minimapPendingY = std::floor(py / s_minimapCacheSlack) * s_minimapCacheSlack;
	logf("hud: minimap recenter at %.0f %.0f (player %.0f %.0f)", (double)s_minimapPendingX,
		(double)s_minimapPendingY, (double)px, (double)py);
	logFlush();
	// The cache render reuses the frame geometry arena's dynamic part and draws into a different GE render target:
	// finish the scene/earlier HUD list first, then sync after it before the arena is reused.
	pspFlushDrawList();
	const uint32_t renderStart = sceKernelGetSystemTimeLow();
	const int draws = pspRenderLocalMapCache(world, s_minimapPendingX, s_minimapPendingY, s_minimapCacheExtent,
		world.player.feet[2] + 600.0f, 3000.0f, pspCurrentDrawBuffer(), GU_RGBA(12, 10, 8, 255));
	pspFlushDrawList();
	s_minimapRenderUs = (unsigned int)(sceKernelGetSystemTimeLow() - renderStart);
	++s_minimapCacheRenders;
#if defined(MWPSP_PROFILE)
	if (s_minimapCacheRenders == 1)
		logf("hud: minimap %dx%d local map draws %d (cache)", kPspMinimapCacheSize, kPspMinimapCacheSize, draws);
#endif
	if (draws >= 0)
		s_minimapCachePending = true;
}

void drawPspHud(World& world)
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	// The werewolf's view: the fur at the screen edges over the world, under the HUD and blind fader (OpenMW's
	// setWerewolfOverlay / Session::drawWerewolfView), only in first person.
	if (world.stats.werewolf && !s_session.thirdPerson
		&& pspLoadHudArt(world, "werewolf_overlay", s_hudWerewolfOverlay, s_hudWerewolfOverlayTried,
			s_hudWerewolfOverlayOk))
	{
		UiPiece full = { 0, 0, s_hudWerewolfOverlay.width, s_hudWerewolfOverlay.height };
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		pspDrawUiPiece(s_hudWerewolfOverlay, full, 0.0f, 0.0f, 480.0f, 272.0f, 0xFFFFFFFFu);
		sceGuDisable(GU_BLEND);
	}
	// Blind: black over the world, under the HUD (OpenMW's black fader; MW3DS draws it at the head of its HUD too).
	if (const int blind = s_session.blindView())
	{
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(0, 0, 0, static_cast<unsigned int>(blind * 255 / 100)));
		sceGuDisable(GU_BLEND);
	}
#if defined(MWPSP_AUTOINPUT)
	if (s_forcePlay)
		s_session.breath = 10.0f;      // verification run: exercise the panel without an underwater scene
#endif
	// OpenMW's openmw_hud.layout, the original composition: health/magicka/fatigue bars and the weapon/spell/sneak
	// boxes stand on one line above the bottom edge (12 and 81/121/161 by 147 of a 300x200 view), the effects box is
	// right-aligned to the minimap, the minimap is the 65x65 box at the bottom-right (compass bottom-left, 32x32,
	// rotating), the cell name is right-aligned at y 87 and the drowning bar is a centred dialogue at the top.
	// PSP is 480x272. The height scale (1.36) keeps the proportions; left/right anchors keep the layout on the edge.
	// OpenMW's openmw_hud.layout is authored in a 300x200 design space. The PSP draws it at the layout's own pixel
	// sizes (the 65x12 bars, 36x36 boxes and 65x65 minimap the original shows) rather than enlarging the design to
	// the 272-pixel screen height, which made the HUD about a third bigger than the original. The design's bottom
	// edge is anchored to the screen's bottom and its left/right margins to the screen's edges: a design y maps to
	// 272 - (200 - y) * kHudScale. Raise kHudScale to enlarge the whole HUD proportionally again.
	const float kHudScale = 1.0f;
	const float hudTop = 272.0f - 200.0f * kHudScale;
	auto designX = [&](float x) { return x * kHudScale; };
	auto designY = [&](float y) { return hudTop + y * kHudScale; };
	auto designSize = [&](float v) { return v * kHudScale; };
	const float boxX = designX(81.0f), boxY = designY(147.0f), boxW = designSize(36.0f);
	const Object* weapon = s_session.playerWeapon();
	InventoryItem* weaponItem = s_session.playerWeaponItem();
	const std::string& spellId = world.stats.selectedSpell;
	std::string spellName;
	int spellIcon = -1, spellCost = 0, spellChance = 0;
	if (!spellId.empty())
	{
		auto spell = world.game.spells.find(spellId);
		if (spell != world.game.spells.end())
		{
			spellName = spell->second.name;
			spellCost = spell->second.cost;
			spellChance = s_session.castChance(spell->second);
			if (!spell->second.effects.empty())
			{
				auto effect = world.game.magicEffects.find(spell->second.effects[0].effect);
				if (effect != world.game.magicEffects.end())
					spellIcon = effect->second.iconIx;
			}
		}
	}
	static std::vector<ActiveEffect> hudEffects;
	pspHudEffects(world, hudEffects);
	int effectIcons[6] = {};
	int effectCount = 0;
	for (const ActiveEffect& effect : hudEffects)
	{
		if (effectCount >= 6)
			break;
		auto def = world.game.magicEffects.find(effect.effect);
		if (def != world.game.magicEffects.end() && def->second.iconIx >= 0)
			effectIcons[effectCount++] = def->second.iconIx;
	}
	// A box, as the original HUD's HUD_Box skin: a dark panel with the gold bevel.
	auto hudBox = [](float x, float y, float w, float h) {
		uiRect(x, y, w, h, GU_RGBA(12, 10, 8, 232));
		pspFrame("menu_thin_border", x, y, w, h);
	};
	auto hudBar = [](float x, float y, float w, float h, float fraction, const char* texture,
		PlatformTexture& tex, bool& tried, bool& ok, unsigned int fallback) {
		uiRect(x, y, w, h, GU_RGBA(8, 7, 5, 255));
		fraction = std::max(0.0f, std::min(1.0f, fraction));
		if (pspLoadNamedUiTexture(texture, tex, tried, ok) && tex.data)
		{
			UiPiece full = { 0, 0, tex.width, tex.height };
			sceGuEnable(GU_BLEND);
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
			pspDrawUiPiece(tex, full, x + 1.0f, y + 1.0f, (w - 2.0f) * fraction, h - 2.0f, 0xFFFFFFFFu);
			sceGuDisable(GU_BLEND);
		}
		else
			uiRect(x + 1.0f, y + 1.0f, (w - 2.0f) * fraction, h - 2.0f, fallback);
		// The original MW_EnergyBar skin's bevel, from the menu's small energy bar pieces.
		if (pspLoadNamedUiTexture("menu_small_energy_bar_top", s_hudBarTop, s_hudBarTopTried, s_hudBarTopOk)
			&& pspLoadNamedUiTexture("menu_small_energy_bar_bottom", s_hudBarBottom, s_hudBarBottomTried,
				s_hudBarBottomOk)
			&& pspLoadNamedUiTexture("menu_small_energy_bar_vert", s_hudBarVert, s_hudBarVertTried, s_hudBarVertOk))
		{
			sceGuEnable(GU_BLEND);
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
			UiPiece top = { 0, 0, s_hudBarTop.width, s_hudBarTop.height };
			UiPiece bottom = { 0, 0, s_hudBarBottom.width, s_hudBarBottom.height };
			UiPiece vert = { 0, 0, s_hudBarVert.width, s_hudBarVert.height };
			pspDrawUiPiece(s_hudBarTop, top, x, y, w, 2.0f, 0xFFFFFFFFu);
			pspDrawUiPiece(s_hudBarBottom, bottom, x, y + h - 2.0f, w, 2.0f, 0xFFFFFFFFu);
			pspDrawUiPiece(s_hudBarVert, vert, x, y + 2.0f, 2.0f, h - 4.0f, 0xFFFFFFFFu);
			pspDrawUiPiece(s_hudBarVert, vert, x + w - 2.0f, y + 2.0f, 2.0f, h - 4.0f, 0xFFFFFFFFu);
			sceGuDisable(GU_BLEND);
		}
		else
		{
			const unsigned int gold = GU_RGBA(185, 143, 78, 255);
			uiRect(x, y, w, 1.0f, gold);
			uiRect(x, y + h - 1.0f, w, 1.0f, gold);
			uiRect(x, y, 1.0f, h, gold);
			uiRect(x + w - 1.0f, y, 1.0f, h, gold);
		}
	};
	// Health, magicka, fatigue: the original's stacked 65x12 bars, no icons (the icons belong to the hover tooltips).
	const float values[3] = { world.stats.health, world.stats.magicka, world.stats.fatigue };
	const float maxima[3] = { world.stats.healthMax, world.stats.magickaMax, world.stats.fatigueMax };
	const char* barNames[3] = { "menu_bar_red", "menu_bar_blue", "menu_bar_green" };
	PlatformTexture* barTextures[3] = { &s_hudBarRed, &s_hudBarBlue, &s_hudBarGreen };
	bool* barTried[3] = { &s_hudBarRedTried, &s_hudBarBlueTried, &s_hudBarGreenTried };
	bool* barOk[3] = { &s_hudBarRedOk, &s_hudBarBlueOk, &s_hudBarGreenOk };
	const unsigned int barFallback[3] = { static_cast<unsigned int>(GU_RGBA(202, 48, 36, 255)),
		static_cast<unsigned int>(GU_RGBA(64, 106, 224, 255)),
		static_cast<unsigned int>(GU_RGBA(54, 176, 82, 255)) };
	for (int i = 0; i < 3; ++i)
		hudBar(designX(12.0f), designY(147.0f + i * 15.0f), designSize(65.0f), designSize(12.0f),
			maxima[i] > 0.0f ? values[i] / maxima[i] : 0.0f,
			barNames[i], *barTextures[i], *barTried[i], *barOk[i], barFallback[i]);
	// Enemy health: the original's 65x12 bar above the player's, shown for the last enemy hit (combat sets enemyRef and
	// enemyUntil for 6 s). Verification runs do not pin it: the forced target only supplies the crosshair name below.
	const int enemy = s_session.enemyRef;
	if (enemy >= 0 && enemy < static_cast<int>(world.refs.size()) && world.time < s_session.enemyUntil)
	{
		const Ref& e = world.refs[enemy];
		if (e.healthMax > 0.0f)
			hudBar(designX(12.0f), designY(132.0f), designSize(65.0f), designSize(12.0f),
				e.health / e.healthMax, "menu_bar_red", s_hudBarRed, s_hudBarRedTried, s_hudBarRedOk,
				GU_RGBA(190, 58, 48, 235));
	}
	// The equipped weapon's box and its durability bar (OpenMW's WeapBox 36x36 + WeapStatus 36x6, scaled).
	hudBox(boxX, boxY, boxW, boxW);
	if (weapon && weapon->iconIx >= 0)
		pspDrawItemIcon(weapon->iconIx, boxX + designSize(2.0f), boxY + designSize(2.0f), designSize(32.0f));
	else if (world.stats.werewolf
		&& pspLoadHudArt(world, "werewolf_hand", s_hudWerewolfHand, s_hudWerewolfHandTried, s_hudWerewolfHandOk))
	{
		// A werewolf with no weapon: the original claw icon (Session::hudHandArt / tx_werewolf_hand).
		UiPiece full = { 0, 0, s_hudWerewolfHand.width, s_hudWerewolfHand.height };
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		pspDrawUiPiece(s_hudWerewolfHand, full, boxX + designSize(2.0f), boxY + designSize(2.0f),
			designSize(32.0f), designSize(32.0f), 0xFFFFFFFFu);
		sceGuDisable(GU_BLEND);
	}
	else if (pspLoadKeyIcon("stealth_handtohand", s_hudHand, s_hudHandTried, s_hudHandOk))
	{
		UiPiece full = { 0, 0, s_hudHand.width, s_hudHand.height };
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		pspDrawUiPiece(s_hudHand, full, boxX + designSize(2.0f), boxY + designSize(2.0f), designSize(32.0f),
			designSize(32.0f), 0xFFFFFFFFu);
		sceGuDisable(GU_BLEND);
	}
	float durability = 0.0f;
	if (weapon && weaponItem && weapon->health > 0)
	{
		const int condition = weaponItem->condition >= 0 ? weaponItem->condition : weapon->health;
		durability = static_cast<float>(condition) / static_cast<float>(weapon->health);
	}
	const float statusY = designY(183.0f), statusH = designSize(6.0f);
	uiRect(boxX, statusY, boxW, statusH, GU_RGBA(8, 7, 5, 255));
	uiRect(boxX + 1.0f, statusY + 1.0f, (boxW - 2.0f) * std::max(0.0f, std::min(1.0f, durability)),
		statusH - 2.0f, GU_RGBA(190, 166, 72, 235));
	// The selected spell's box and its chance bar (OpenMW's SpellBox and SpellStatus: the cast chance, not the cost).
	const float spellX = designX(121.0f);
	hudBox(spellX, boxY, boxW, boxW);
	if (spellIcon >= 0)
		pspDrawItemIcon(spellIcon, spellX + designSize(2.0f), boxY + designSize(2.0f), designSize(32.0f));
	uiRect(spellX, statusY, boxW, statusH, GU_RGBA(8, 7, 5, 255));
	uiRect(spellX + 1.0f, statusY + 1.0f, (boxW - 2.0f) * (spellChance / 100.0f), statusH - 2.0f,
		GU_RGBA(70, 122, 214, 235));
	// The sneak box (OpenMW's SneakBox), only while sneaking.
	if (world.player.sneaking
		&& pspLoadKeyIcon("stealth_sneak", s_hudSneak, s_hudSneakTried, s_hudSneakOk))
	{
		const float sneakX = designX(161.0f);
		hudBox(sneakX, boxY, boxW, boxW);
		UiPiece full = { 0, 0, s_hudSneak.width, s_hudSneak.height };
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		pspDrawUiPiece(s_hudSneak, full, sneakX + designSize(2.0f), boxY + designSize(2.0f),
			designSize(32.0f), designSize(32.0f), 0xFFFFFFFFu);
		sceGuDisable(GU_BLEND);
	}
	// Active effects, to the left of the minimap on the bottom edge (OpenMW's EffectBox).
	if (effectCount)
	{
		const float iconSize = designSize(20.0f), effectY = designY(169.0f);
		float ex = 480.0f - designSize(12.0f + 65.0f) - designSize(4.0f);
		for (int k = effectCount - 1; k >= 0; --k)
		{
			ex -= iconSize;
			pspDrawItemIcon(effectIcons[k], ex, effectY, iconSize);
			ex -= designSize(2.0f);
		}
	}
	// The weapon/spell name, as the original's WeaponSpellName box: only for five seconds after it changes, and
	// lifted over the enemy health bar while that one shows (OpenMW's setEnemy moves it up by 20 of 200).
	static std::string lastWeaponSpell, shownWeaponSpell;
	static float weaponSpellUntil = -100.0f;
	std::string currentWeaponSpell = spellName.empty() ? (weapon ? weapon->name.str() : "Hand-to-hand") : spellName;
	if (currentWeaponSpell != lastWeaponSpell)
	{
		lastWeaponSpell = currentWeaponSpell;
		shownWeaponSpell = currentWeaponSpell;
		weaponSpellUntil = world.time + 5.0f;
	}
	const bool enemyBarShown = enemy >= 0 && enemy < static_cast<int>(world.refs.size())
		&& world.time < s_session.enemyUntil && world.refs[enemy].healthMax > 0.0f;
	if (world.time < weaponSpellUntil && !shownWeaponSpell.empty())
		uiTextScaled(shownWeaponSpell.c_str(), designX(14.0f), designY(enemyBarShown ? 97.0f : 117.0f), 0.78f,
			GU_RGBA(205, 184, 145, 255));
	// The cell name, right-aligned and only for five seconds after the cell changes (OpenMW's CellName at 0 87).
	static std::string lastCellName, shownCellName;
	static float cellNameUntil = -100.0f;
	std::string cellName = world.cellName();
	if (cellName != lastCellName)
	{
		lastCellName = cellName;
		shownCellName = cellName;
		cellNameUntil = world.time + 5.0f;
#if defined(MWPSP_PROFILE)
		logf("hud: cell %s", shownCellName.c_str());
#endif
	}
	if (world.time < cellNameUntil && !shownCellName.empty())
	{
		// Right-aligned in the original's 285/300-wide CellName box, in the HUD's small print. A region/cell name that
		// would run over the crosshair shows its local part (the old 3DS HUD's rule), and while the drowning dialogue
		// shows (a higher layer in the original) the name sits just below its bottom edge.
		std::string cellLabel = shownCellName;
		const size_t comma = cellLabel.find(", ");
		if (comma != std::string::npos && comma + 2 < cellLabel.size())
			cellLabel = cellLabel.substr(comma + 2);
		const float nameScale = 0.78f;
		const float nameWidth = pspUiTextWidthScaled(cellLabel.c_str(), nameScale);
		uiTextScaled(cellLabel.c_str(), 480.0f - designSize(15.0f) - nameWidth, 118.0f, nameScale,
			GU_RGBA(205, 184, 145, 255));
	}
	// Breath: the original's centred 230x58 dialogue above the view (OpenMW's DrowningBar), scaled.
	if (s_session.breath >= 0.0f)
	{
		const float full = std::max(1.0f, world.game.gmstf("fholdbreathtime", 20.0f));
		const float frac = std::max(0.0f, std::min(1.0f, s_session.breath / full));
		const float pw = designSize(230.0f), ph = designSize(58.0f);
		const float px = 240.0f - pw * 0.5f, py = designSize(36.0f);
		uiRect(px, py, pw, ph, GU_RGBA(20, 17, 13, 242));
		pspFrame("menu_thin_border", px, py, pw, ph);
		const char* label = s_session.breath > 0.0f ? "Breath" : "Drowning!";
		const float lw = pspUiTextWidth(label);
		uiText(label, 240.0f - lw * 0.5f, py + designSize(3.0f),
			GU_RGBA(s_session.breath > 0.0f ? 239 : 232, 211, 157, 255));
		uiRect(px + designSize(11.0f), py + designSize(29.0f), designSize(200.0f), designSize(10.0f),
			GU_RGBA(8, 7, 5, 255));
		uiRect(px + designSize(13.0f), py + designSize(31.0f), designSize(196.0f) * frac, designSize(6.0f),
			GU_RGBA(120, 170, 230, 235));
#if defined(MWPSP_PROFILE)
		static bool loggedBreath;
		if (!loggedBreath)
		{
			logf("hud: breath %.1f", (double)s_session.breath);
			loggedBreath = true;
		}
#endif
	}
#if !MWPSP_NO_MINIMAP
	// The minimap: the original's 65x65 HUD box, the rotating compass in its bottom-left corner.
	const float mmW = designSize(65.0f), mmH = designSize(65.0f);
	const float mmX = 480.0f - designSize(12.0f) - mmW, mmY = designY(124.0f);
	uiRect(mmX, mmY, mmW, mmH, GU_RGBA(12, 10, 8, 245));
	const float mmExtent = 1024.0f, mmInX = mmX + designSize(2.0f), mmInY = mmY + designSize(2.0f);
	const float mmInW = mmW - designSize(4.0f), mmInH = mmH - designSize(4.0f);
	// The map picture is a 128x128 VRAM texture of the current cell rendered top-down around an anchor point. It is
	// only re-rendered when the cell changes or the player walks out of the anchor's slack; every frame just samples
	// the texture as one 2D quad (drawn in the HUD's own list, so no GE sync and no viewport switch per frame).
	pspRefreshMinimapCache(world);
	const float mapCX = mmX + mmW * 0.5f, mapCY = mmY + mmH * 0.5f;
	auto mapScreenX = [&](float wx) { return mapCX + (wx - world.player.feet[0]) / mmExtent * mmInW; };
	auto mapScreenY = [&](float wy) { return mapCY - (wy - world.player.feet[1]) / mmExtent * mmInH; };
	if (s_minimapCacheValid && s_minimapCacheTexture.data)
	{
		const float half = s_minimapCacheExtent * 0.5f;
		const float qx0 = mapScreenX(s_minimapAnchorX - half), qx1 = mapScreenX(s_minimapAnchorX + half);
		const float qy0 = mapScreenY(s_minimapAnchorY + half), qy1 = mapScreenY(s_minimapAnchorY - half);
		const UiPiece fullCache = { 0, 0, static_cast<unsigned short>(kPspMinimapCacheSize),
			static_cast<unsigned short>(kPspMinimapCacheSize) };
		sceGuEnable(GU_SCISSOR_TEST);
		sceGuScissor(static_cast<int>(mmInX), static_cast<int>(mmInY), static_cast<int>(mmInW),
			static_cast<int>(mmInH));
		pspDrawUiPiece(s_minimapCacheTexture, fullCache, qx0, qy0, qx1 - qx0, qy1 - qy0, 0xFFFFFFFFu);
		sceGuScissor(0, 0, 480, 272);
	}
	// The minimap's fog of war (a saved 32x32 level grid over an interior's local map) and its door markers, as
	// OpenMW's LocalMapBase draws them. Unseen squares stay dark; explored ones clear as the player walks.
	if (world.current >= 0 && world.cells[world.current].interior)
	{
		float minXY[2], fogSize = 0.0f;
		if (pspInteriorMapBounds(world.here(), minXY, fogSize))
		{
			const std::string key = lower(world.cells[world.current].name);
			auto found = world.mapFog.find(key);
			if (found != world.mapFog.end())
				if (const PlatformTexture* fog = pspFogTexture(found->second, key))
				{
					// The grid is a saved 32x32 level map over the cell's local bounds; one bilinear quad replaces the
					// per-square rectangles that showed their 32x32 stair-step edges.
					const float fogX0 = mapScreenX(minXY[0]);
					const float fogX1 = mapScreenX(minXY[0] + fogSize);
					const float fogY0 = mapScreenY(minXY[1] + fogSize);
					const float fogY1 = mapScreenY(minXY[1]);
					pspDrawFogRect(*fog, fogX0, fogY0, fogX1, fogY1, static_cast<int>(mmInX),
						static_cast<int>(mmInY), static_cast<int>(mmInW), static_cast<int>(mmInH));
#if defined(MWPSP_PROFILE)
					static bool loggedHudFog;
					if (!loggedHudFog)
					{
						logf("hud: fog %dx%d bilinear", World::kMapFog, World::kMapFog);
						loggedHudFog = true;
					}
#endif
				}
		}
	}
	for (const LoadedCell* loaded : world.loaded)
	{
		if (!loaded)
			continue;
		for (const DoorMesh& door : loaded->cell.doors)
		{
			if (door.ref < 0 || static_cast<size_t>(door.ref) >= world.refs.size())
				continue;
			const Ref& ref = world.refs[door.ref];
			if (!ref.visible())
				continue;
			const float sx = mapScreenX(ref.pos[0]), sy = mapScreenY(ref.pos[1]);
			if (sx < mmInX + 3.0f || sx > mmInX + mmInW - 3.0f || sy < mmInY + 3.0f
				|| sy > mmInY + mmInH - 3.0f)
				continue;
			// A hollow square, the original's door marker: a dark rim, a bright ring, a clear middle.
			uiRect(sx - 3.0f, sy - 3.0f, 6.0f, 6.0f, GU_RGBA(25, 20, 13, 220));
			uiRect(sx - 2.5f, sy - 2.5f, 5.0f, 1.0f, GU_RGBA(239, 211, 157, 255));
			uiRect(sx - 2.5f, sy + 1.5f, 5.0f, 1.0f, GU_RGBA(239, 211, 157, 255));
			uiRect(sx - 2.5f, sy - 1.5f, 1.0f, 3.0f, GU_RGBA(239, 211, 157, 255));
			uiRect(sx + 1.5f, sy - 1.5f, 1.0f, 3.0f, GU_RGBA(239, 211, 157, 255));
		}
	}
	// Tribunal custom map notes: the current interior's notes and the outdoors' (empty cell) ones, as the original's
	// small red square markers.
	{
		const bool interior = world.current >= 0 && world.cells[world.current].interior;
		const std::string cellKey = interior ? lower(world.cells[world.current].name) : std::string();
		int notesDrawn = 0;
		for (const World::MapNote& note : world.mapNotes)
		{
			if (!note.cell.empty() && (!interior || note.cell != cellKey))
				continue;
			if (note.cell.empty() && interior)
				continue;      // the outdoors' notes belong on the world map, not on an interior's minimap
			const float sx = mapScreenX(note.x), sy = mapScreenY(note.y);
			if (sx < mmInX + 4.0f || sx > mmInX + mmInW - 4.0f || sy < mmInY + 4.0f
				|| sy > mmInY + mmInH - 4.0f)
				continue;
			pspDrawMapNoteMarker(sx, sy, 7.0f);
			++notesDrawn;
		}
#if defined(MWPSP_PROFILE)
		static bool loggedHudNotes;
		if (notesDrawn && !loggedHudNotes)
		{
			logf("hud: note markers %d", notesDrawn);
			loggedHudNotes = true;
		}
#endif
	}
	{
		PspDetectView view = { "hud minimap", world.player.feet[0], world.player.feet[1], mapCX, mapCY,
			mmInW / mmExtent, mmInH / mmExtent, mmInX + 2.0f, mmInY + 2.0f, mmInW - 4.0f, mmInH - 4.0f };
		pspDrawDetectedMarkers(world, view);
	}
	pspFrame("menu_thin_border", mmX, mmY, mmW, mmH);
	if (pspLoadNamedUiTexture("compass", s_hudCompass, s_hudCompassTried, s_hudCompassOk))
	{
		UiPiece full = { 0, 0, s_hudCompass.width, s_hudCompass.height };
		pspDrawUiPieceRotated(s_hudCompass, full, mmX + designSize(18.0f), mmY + mmH - designSize(18.0f),
			designSize(32.0f), -world.player.yaw, 0xFFFFFFFFu);
	}
	// The four quick keys (OpenMW/MW3DS drawQuickStrip), left of the minimap: direction letter, item icon or spell initials.
	{
		static const char* const dirs[4] = { "U", "R", "D", "L" };
		const float slot = 26.0f;
		const float qy = mmY;
		const float qx = mmX - 8.0f - 4.0f * (slot + 2.0f);
		int assigned = 0;
		for (int k = 0; k < 4; ++k)
		{
			const float x = qx + k * (slot + 2.0f);
			const std::string& q = world.stats.quickKeys[k];
			uiRect(x, qy, slot, slot, GU_RGBA(12, 10, 8, 232));
			pspFrame("menu_thin_border", x, qy, slot, slot);
			uiTextScaled(dirs[k], x + 2.0f, qy + 1.0f, 0.45f, GU_RGBA(239, 211, 157, 255));
			if (!q.empty())
			{
				++assigned;
				const bool isSpell = q.compare(0, 6, "magic:") == 0 && q.compare(0, 11, "magic:item:") != 0;
				const std::string id = q.compare(0, 4, "inv:") == 0 ? q.substr(4)
					: q.compare(0, 11, "magic:item:") == 0 ? q.substr(11)
					: q.compare(0, 6, "magic:") == 0 ? q.substr(6) : q;
				const Object* object = isSpell ? nullptr : world.game.object(id);
				bool iconDrawn = false;
				if (object && object->iconIx >= 0)
					iconDrawn = pspDrawItemIcon(object->iconIx, x + 2.0f, qy + 4.0f, slot - 4.0f);
				if (!iconDrawn)
				{
					std::string name = isSpell
						? (world.game.spells.count(id) ? world.game.spells.find(id)->second.name : id)
						: object ? object->name.str() : id;
					if (name.size() > 3) name.resize(3);
					const float tw = pspUiTextWidthScaled(name.c_str(), 0.5f);
					uiTextScaled(name.c_str(), x + (slot - tw) * 0.5f, qy + slot * 0.5f - 2.0f, 0.5f,
						isSpell ? GU_RGBA(175, 195, 235, 255) : GU_RGBA(205, 184, 145, 255));
				}
			}
		}
#if defined(MWPSP_PROFILE)
		static bool loggedQuickKeys;
		static int lastAssigned = -1;
		if (assigned != lastAssigned)
		{
			lastAssigned = assigned;
			if (assigned && !loggedQuickKeys)
			{
				loggedQuickKeys = true;
				logf("hud: quick key slots %d assigned (U R D L)", assigned);
			}
		}
#endif
	}
#if defined(MWPSP_PROFILE)
	static bool loggedMinimap;
	if (!loggedMinimap)
	{
		logf("hud: minimap %dx%d cached map %d px (%.0f u), player %.1f %.1f", (int)mmW, (int)mmH,
			kPspMinimapCacheSize, s_minimapCacheExtent, (double)world.player.feet[0], (double)world.player.feet[1]);
		loggedMinimap = true;
	}
#endif
#endif
	// Aimed target: its name under the crosshair (Morrowind shows the name of what it looks at there; the health bar
	// is the enemy bar above the player's, not a second one at the crosshair).
	std::string targetName;
#if defined(MWPSP_AUTOINPUT)
	const int target = s_session.target >= 0 ? s_session.target : s_forceHudTarget;
#else
	const int target = s_session.target;
#endif
	if (target >= 0 && target < static_cast<int>(world.refs.size()))
	{
		const Ref& aimed = world.refs[target];
		if (aimed.actor >= 0 && aimed.actor < static_cast<int>(world.game.actors.size()) && aimed.healthMax > 0.0f)
		{
			targetName = world.game.actors[aimed.actor].name.str();
			if (targetName.size() > 24) targetName.resize(24);
			const float nameScale = 0.8f;
			const float tw = pspUiTextWidthScaled(targetName.c_str(), nameScale);
			uiRect(240.0f - tw * 0.5f - 3.0f, 151.0f, tw + 6.0f, 14.0f, GU_RGBA(12, 10, 8, 180));
			uiTextScaled(targetName.c_str(), 240.0f - tw * 0.5f, 153.0f, nameScale, GU_RGBA(239, 232, 215, 255));
#if defined(MWPSP_PROFILE)
			static bool loggedTarget;
			if (!loggedTarget)
			{
				logf("hud: target %s hp %.0f/%.0f", targetName.c_str(), (double)aimed.health,
					(double)aimed.healthMax);
				loggedTarget = true;
			}
#endif
		}
	}
	// Hit indicators: the floating damage/absorb numbers at the blow, rising and fading (MW3DS's addIndicator; the
	// shared push leaves the 3DS's draw-time tick, and this HUD ticks them in the update instead).
	if (!s_session.indicators.empty())
	{
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
#if defined(MWPSP_PROFILE)
		static bool loggedIndicators;
		if (!loggedIndicators)
		{
			logf("hud: hit indicators %d", (int)s_session.indicators.size());
			loggedIndicators = true;
		}
#endif
		for (const auto& d : s_session.indicators)
		{
			const float alpha = std::max(0.0f, std::min(1.0f, d.timer));
			const float tw = pspUiTextWidthScaled(d.text.c_str(), 0.6f);
			const float x = d.x * (480.0f / 400.0f) - tw * 0.5f;
			const float y = d.y * (272.0f / 240.0f);
			uiRect(x - 2.0f, y - 1.0f, tw + 4.0f, 14.0f,
				GU_RGBA(12, 10, 8, static_cast<unsigned int>(alpha * 150.0f)));
			uiTextScaled(d.text.c_str(), x, y, 0.6f,
				GU_RGBA((d.rgb >> 16) & 255, (d.rgb >> 8) & 255, d.rgb & 255,
					static_cast<unsigned int>(alpha * 255.0f)));
		}
		sceGuDisable(GU_BLEND);
	}
	// The crosshair: the original target.dds, centred.
	if (pspLoadNamedUiTexture("target", s_hudTarget, s_hudTargetTried, s_hudTargetOk))
	{
		UiPiece full = { 0, 0, s_hudTarget.width, s_hudTarget.height };
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		pspDrawUiPiece(s_hudTarget, full, 240.0f - designSize(13.5f), 136.0f - designSize(13.5f),
			designSize(27.0f), designSize(27.0f), 0xFFFFFFFFu);
		sceGuDisable(GU_BLEND);
	}
	else
	{
		uiRect(237.0f, 135.0f, 6.0f, 2.0f, GU_RGBA(232, 224, 200, 220));
		uiRect(239.0f, 133.0f, 2.0f, 6.0f, GU_RGBA(232, 224, 200, 220));
	}
	const float weaponCharge = weaponItem ? world.chargeOf(*weaponItem) : -1.0f;
	const SpellDef* weaponEnch = weaponItem ? world.enchantmentOf(*weaponItem) : nullptr;
#if defined(MWPSP_PROFILE)
	static bool loggedHud;
	if (!loggedHud)
	{
		logf("hud: weapon %s icon %d, spell %s icon %d, effects %d, sneak %d",
			weapon ? weapon->id.str().c_str() : "-", weapon ? weapon->iconIx : -1,
			spellId.empty() ? "-" : spellId.c_str(), spellIcon, effectCount, world.player.sneaking ? 1 : 0);
		loggedHud = true;
	}
	if (weaponEnch && weaponEnch->charge > 0 && weaponCharge >= 0.0f)
	{
		static bool loggedWeaponCharge;
		if (!loggedWeaponCharge)
		{
			logf("hud: weapon charge %.0f/%.0f", (double)weaponCharge, (double)weaponEnch->charge);
			loggedWeaponCharge = true;
		}
	}
	if (spellCost > 0)
	{
		static bool loggedSpellCost;
		if (!loggedSpellCost)
		{
			logf("hud: spell %s cost %d, magicka %.0f", spellId.c_str(), spellCost,
				(double)world.stats.magicka);
			loggedSpellCost = true;
		}
	}
#endif
	(void)spellCost;
	(void)weaponCharge;
	(void)weaponEnch;
	// The red edge wash when the player is hurt: four bands fading to nothing inward, as OpenMW/MW3DS draw it.
	if (s_session.hurtFlash > 0.0f)
	{
#if defined(MWPSP_PROFILE)
		static bool loggedHurtFlash;
		if (!loggedHurtFlash)
		{
			logf("hud: hurt flash %.1f", (double)s_session.hurtFlash);
			loggedHurtFlash = true;
		}
#endif
		const unsigned int alpha = static_cast<unsigned int>(std::min(1.0f, s_session.hurtFlash) * 110.0f);
		const unsigned int edge = GU_RGBA(200, 0, 0, alpha), none = GU_RGBA(200, 0, 0, 0);
		auto band = [](float x, float y, float w, float h, unsigned int tl, unsigned int tr, unsigned int bl,
			unsigned int br) {
			pspReserveDrawList(sizeof(UiVertex) * 6 + 64);
			UiVertex* v = static_cast<UiVertex*>(sceGuGetMemory(sizeof(UiVertex) * 6));
			const UiVertex pts[6] = { { tl, x, y, 0.0f }, { tr, x + w, y, 0.0f }, { bl, x, y + h, 0.0f },
				{ tr, x + w, y, 0.0f }, { br, x + w, y + h, 0.0f }, { bl, x, y + h, 0.0f } };
			std::copy(pts, pts + 6, v);
			sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 6, nullptr, v);
		};
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		const float bandH = 272.0f * 50.0f / 240.0f, bandW = 480.0f * 70.0f / 400.0f;
		band(0.0f, 0.0f, 480.0f, bandH, edge, edge, none, none);
		band(0.0f, 272.0f - bandH, 480.0f, bandH, none, none, edge, edge);
		band(0.0f, 0.0f, bandW, 272.0f, edge, none, edge, none);
		band(480.0f - bandW, 0.0f, bandW, 272.0f, none, edge, none, edge);
		sceGuDisable(GU_BLEND);
	}
	sceGuEnable(GU_DEPTH_TEST);
}

// A script's message box: the game's own tutorial text, and its buttons (Ok, and the few that ask something).
// Mirrors the 3DS messagebox layout: left-aligned wrapped text; the buttons stack along the bottom when they fit, else
// they move to a right-hand column and the text scrolls in the left column with a proportional scrollbar.
void drawPspMessage(Session& session)
{
	if (session.messages.empty())
		return;
	const MessageState& message = session.messages.front();
	const int buttonCount = static_cast<int>(message.buttons.size());
	if (s_messageFocus >= buttonCount)
		s_messageFocus = std::max(0, buttonCount - 1);
	const float lineH = s_fontTextureOk ? pspThemeLineHeight() : 13.0f;
	auto wrapText = [](const std::string& text, float maxWidth) {
		std::vector<std::string> out;
		std::string line;
		size_t pos = 0;
		while (pos <= text.size())
		{
			const size_t end = text.find('\n', pos);
			const size_t stop = end == std::string::npos ? text.size() : end;
			std::string word;
			auto flushWord = [&]() {
				if (word.empty())
					return;
				if (line.empty())
					line = word;
				else if (pspUiTextWidth((line + " " + word).c_str()) <= maxWidth)
					line += " " + word;
				else
				{
					out.push_back(line);
					line = word;
				}
				word.clear();
			};
			for (size_t i = pos; i < stop; ++i)
			{
				const char c = text[i];
				if (c == ' ' || c == '\t' || c == '\r')
					flushWord();
				else
					word.push_back(c);
			}
			flushWord();
			if (!line.empty())
				out.push_back(line);
			line.clear();
			if (end == std::string::npos)
				break;
			pos = end + 1;
		}
		if (out.empty())
			out.push_back("");
		return out;
	};
	const float panelX = 24.0f, panelY = 18.0f, panelW = 432.0f, panelH = 236.0f;
	const float buttonH = 24.0f, buttonGap = 4.0f;
	const float textX = 40.0f, textY = 32.0f;
	const float fullTextW = 400.0f;
	const float footerY = 225.0f;
	const float totalButtonH = buttonCount > 0 ? buttonCount * buttonH + (buttonCount - 1) * buttonGap : 0.0f;
	const float bottomByStart = panelY + panelH - 34.0f - totalButtonH;
	const float bottomTextH = std::max(lineH, bottomByStart - textY - 8.0f);
	const int bottomRows = std::max(1, static_cast<int>(bottomTextH / lineH));
	std::vector<std::string> lines = wrapText(message.text, fullTextW);
	const bool sidebar = static_cast<int>(lines.size()) > bottomRows && buttonCount > 0;
	float textW = fullTextW;
	int rows = bottomRows;
	if (sidebar)
	{
		textW = 258.0f;
		rows = std::max(1, static_cast<int>((footerY - 8.0f - textY) / lineH));
		lines = wrapText(message.text, textW);
	}
	const int total = static_cast<int>(lines.size());
	s_messageScroll = std::max(0, std::min(s_messageScroll, std::max(0, total - rows)));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(panelX, panelY, panelW, panelH, GU_RGBA(26, 22, 18, 248));
	// HUD_Box's inset fill edge: a dim highlight along the top/left and a darker shadow along the bottom/right inside
	// the original 9-slice frame.
	uiRect(panelX + 4.0f, panelY + 4.0f, panelW - 8.0f, 1.0f, GU_RGBA(58, 48, 35, 255));
	uiRect(panelX + 4.0f, panelY + 5.0f, 1.0f, panelH - 10.0f, GU_RGBA(50, 42, 31, 255));
	uiRect(panelX + 4.0f, panelY + panelH - 5.0f, panelW - 8.0f, 1.0f, GU_RGBA(12, 10, 8, 255));
	uiRect(panelX + panelW - 5.0f, panelY + 5.0f, 1.0f, panelH - 10.0f, GU_RGBA(14, 12, 9, 255));
	pspFrame("menu_thin_border", panelX, panelY, panelW, panelH);
	for (int i = s_messageScroll; i < total && i < s_messageScroll + rows; ++i)
		uiText(lines[i].c_str(), textX, textY + (i - s_messageScroll) * lineH,
			GU_RGBA(239, 232, 215, 255));
	// Proportional scrollbar when the text cannot all show at once.
	if (total > rows)
	{
		const float trackX = sidebar ? textX + textW + 4.0f : textX + fullTextW + 4.0f;
		const float trackY = textY;
		const float trackH = rows * lineH;
		static PlatformTexture track{}, thumb{};
		static bool trackTried = false, trackOk = false, thumbTried = false, thumbOk = false;
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		if (pspLoadNamedUiTexture("menu_scroll_bar_vert", track, trackTried, trackOk))
		{
			UiPiece full = { 0, 0, track.width, track.height };
			pspDrawUiPiece(track, full, trackX, trackY, 7.0f, trackH, 0xFFFFFFFFu);
		}
		else
			uiRect(trackX, trackY, 3.0f, trackH, GU_RGBA(77, 59, 34, 255));
		if (pspLoadNamedUiTexture("menu_scroll_button_vert", thumb, thumbTried, thumbOk))
		{
			const float frac = static_cast<float>(rows) / static_cast<float>(total);
			const float thumbH = std::max(14.0f, trackH * frac);
			const int maxScroll = std::max(1, total - rows);
			const float thumbY = trackY + (trackH - thumbH) * (static_cast<float>(s_messageScroll) / maxScroll);
			UiPiece full = { 0, 0, thumb.width, thumb.height };
			pspDrawUiPiece(thumb, full, trackX, thumbY, 7.0f, thumbH, 0xFFFFFFFFu);
		}
		else
		{
			const float frac = static_cast<float>(rows) / static_cast<float>(total);
			const float thumbH = std::max(10.0f, trackH * frac);
			const int maxScroll = std::max(1, total - rows);
			const float thumbY = trackY + (trackH - thumbH) * (static_cast<float>(s_messageScroll) / maxScroll);
			uiRect(trackX, thumbY, 3.0f, thumbH, GU_RGBA(239, 211, 157, 255));
		}
		sceGuDisable(GU_BLEND);
	}
	auto drawButton = [&](int i, float x, float y, float w, float h) {
		const std::string& label = message.buttons[i];
		pspFrame("menu_button_frame", x, y, w, h);
		if (i == s_messageFocus)
			uiRect(x + 3.0f, y + 3.0f, w - 6.0f, h - 6.0f, GU_RGBA(77, 59, 34, 235));
		float scale = 1.0f;
		const float natural = pspUiTextWidth(label.c_str());
		if (natural > w - 14.0f && natural > 0.0f)
			scale = (w - 14.0f) / natural;
		const float tw = pspUiTextWidthScaled(label.c_str(), scale);
		const float th = 11.0f * scale;
		if (scale < 0.999f)
			uiTextScaled(label.c_str(), x + (w - tw) * 0.5f, y + (h - th) * 0.5f, scale,
				i == s_messageFocus ? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		else
			uiText(label.c_str(), x + (w - tw) * 0.5f, y + (h - 11.0f) * 0.5f,
				i == s_messageFocus ? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	};
	if (sidebar)
	{
		// Right-hand column, like the 3DS messagebox sidebar.
		const float bx = textX + fullTextW - 124.0f, bw = 124.0f;
		float by = textY;
		for (int i = 0; i < buttonCount; ++i)
		{
			drawButton(i, bx, by, bw, 26.0f);
			by += 30.0f;
		}
	}
	else if (buttonCount > 0)
	{
		// Bottom stack: full-width original button strips, as in the 3DS messagebox when the text fits above them.
		for (int i = 0; i < buttonCount; ++i)
			drawButton(i, textX, bottomByStart + i * (buttonH + buttonGap), fullTextW, buttonH);
	}
	uiText(total > rows ? "L R SCROLL   CROSS OK" : "CROSS OK", 40.0f, footerY,
		GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

bool restartSessionFromSave(const std::string& path)
{
	const bool newGame = path == kAutosavePath;
	s_inputState = PspGameplayInputState{};
	s_bookText.clear();
	s_bookKey.clear();
	s_bookPages.clear();
	s_scrollLines.clear();
	pspLogf("reload: free before shutdown %lu KB", (unsigned long)(pspHeapFreeBytes() / 1024));
	s_session.shutdown();
	pspLogf("reload: free after shutdown %lu KB", (unsigned long)(pspHeapFreeBytes() / 1024));
	linearRetire();
	s_session.~Session();
	pspLogf("reload: free after the session destructor %lu KB", (unsigned long)(pspHeapFreeBytes() / 1024));
	linearRetire();      // (the cache's own last entries, freed as it went)
	new (&s_session) Session();
	s_ownedSavePath = newGame ? std::string() : path;
	s_session.dataDir = s_dataRoot.c_str();
	const char* savePath = newGame ? nullptr : s_ownedSavePath.c_str();
	if (s_session.start(s_dataRoot.c_str(), newGame ? s_startCell : std::string(), savePath))
	{
		pspInputSetDeadZone(g_stickZonePct / 100.0f);
		s_session.vm.load(s_session.w);
		s_session.warmWeapon();
		if (newGame)
			pspLogf("starting a new game after death");
		else
			pspLogf("loaded save %s", path.c_str());
		pspLogf("reload: free after Session::start %lu KB", (unsigned long)(pspHeapFreeBytes() / 1024));
		s_menuMode = 0;
		s_menuFocus = 0;
		s_menuNotice = false;
		return true;
	}

	pspLogf("save load failed for %s; restoring starting cell", path.c_str());
	pspLogf("reload: free before shutdown %lu KB", (unsigned long)(pspHeapFreeBytes() / 1024));
	s_session.shutdown();
	pspLogf("reload: free after shutdown %lu KB", (unsigned long)(pspHeapFreeBytes() / 1024));
	linearRetire();
	s_session.~Session();
	pspLogf("reload: free after the session destructor %lu KB", (unsigned long)(pspHeapFreeBytes() / 1024));
	linearRetire();
	new (&s_session) Session();
	s_ownedSavePath.clear();
	s_session.dataDir = s_dataRoot.c_str();
	if (!s_session.start(s_dataRoot.c_str(), s_startCell))
	{
		s_session.shutdown();
		linearRetire();
		s_loaded = false;
		return false;
	}
#if defined(MWPSP_CHARGEN_DONE)
	// (a verification build: character generation is over, so the scripts that lock the world during it - the census
	// office's doors among them - behave as they do for a player who has finished it. Never in a normal build)
	s_session.w.globals["chargenstate"] = -1.0f;
	logf("psp runtime: MWPSP_CHARGEN_DONE, chargen state -1 (the office doors unlock)");
#endif
	pspInputSetDeadZone(g_stickZonePct / 100.0f);
	s_session.vm.load(s_session.w);
	s_session.warmWeapon();
	s_session.toggleGameMenu();
	s_menuMode = 0;
	s_menuFocus = 2;
	s_menuNotice = true;
	return false;
}
}

// M4-UI: start a session from the title menu or an in-game New Game. The menu art is released before the world
// reads, because a town cell needs every spare kilobyte.
void pspTitleFocusDefault();

bool pspStartGame(const char* savePath)
{
	if (s_loaded)
	{
		s_session.shutdown();
		linearRetire();
		s_session.~Session();
		new (&s_session) Session();
		s_loaded = false;
	}
	s_inputState = PspGameplayInputState{};
	s_session.dataDir = s_dataRoot.c_str();
	s_ownedSavePath = savePath ? savePath : std::string();
	const std::string start = savePath ? std::string() : s_startCell;
	// (the menu/title art is not part of the cell's budget: give it back before the world is read)
	pspFreeMenuTexture();
	pspFreeTitleLogo();
	if (!s_session.start(s_dataRoot.c_str(), start, savePath))
	{
		logf("menu: could not start %s", savePath ? savePath : s_startCell.c_str());
		s_session.shutdown();
		linearRetire();
		s_loaded = false;
		s_bootMenu = true;
		s_titleScreen = PSP_TITLE_MAIN;
		s_titleNotice = 1;
		pspLoadMenuTexture();
		pspTitleFocusDefault();
		return false;
	}
	// A title start already owns the same package's theme. Keep that copy (and any font
	// pointers into it) and release the duplicate parsed by the shared loader.
	if (hasUiTheme(s_uiTheme))
		s_session.w.game.ui = UiThemeDef{};
#if defined(MWPSP_CHARGEN_DONE)
	if (!savePath)
	{
		s_session.w.globals["chargenstate"] = -1.0f;
		logf("psp runtime: MWPSP_CHARGEN_DONE, chargen state -1 (the office doors unlock)");
	}
#endif
	pspInputSetDeadZone(g_stickZonePct / 100.0f);
	s_session.vm.load(s_session.w);
	s_session.warmWeapon();
	s_session.savePath = s_ownedSavePath.empty() ? nullptr : s_ownedSavePath.c_str();
	s_loaded = true;
	s_bootMenu = false;
	s_titleScreen = PSP_TITLE_MAIN;
	s_titleNotice = 0;
	s_confirmAction = -1;
	logf("menu: started %s", savePath ? savePath : s_startCell.c_str());
	return true;
}

// Loading screens: a pending start/reload is drawn as one of the original splashes for a frame, then the synchronous
// load runs while that picture is on screen. The main loop owns the GU frame; these functions only queue/load/draw.
enum PspPendingLoad { PSP_LOAD_NONE, PSP_LOAD_START, PSP_LOAD_RESTART, PSP_LOAD_TRAVEL };
PspPendingLoad s_pendingLoad = PSP_LOAD_NONE;
std::string s_pendingLoadPath;
PlatformTexture s_splashTexture{};
int s_splashCursor;

void pspRequestStartGame(const char* path)
{
	s_pendingLoad = PSP_LOAD_START;
	s_pendingLoadPath = path ? path : "";
}

void pspRequestRestart(const std::string& path)
{
	s_pendingLoad = PSP_LOAD_RESTART;
	s_pendingLoadPath = path;
}

void pspRequestTravel()
{
	s_pendingLoad = PSP_LOAD_TRAVEL;
}

void pspFreeLoadingSplash()
{
	if (s_splashTexture.data)
		deferredTexDelete(&s_splashTexture);
}

extern "C" int pspCellRuntimeLoadingPending(void)
{
	return s_pendingLoad != PSP_LOAD_NONE;
}

// Every full-screen 2D pass resets the GE's 2D view: a sub-viewport (the HUD minimap) or a 3D pass can leave the
// offset/scissor where the next screen's quads only partly land.
void pspBegin2d()
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuScissor(0, 0, 480, 272);
	sceGuViewport(2048, 2048, 480, 272);
	sceGuOffset(2048 - 480 / 2, 2048 - 272 / 2);
}

extern "C" int pspCellRuntimeDrawLoadingSplash(void)
{
	// The title/menu and HUD art are not needed while the new world is read; giving them back makes room for the
	// splash beside the old cell's textures on a save load.
	pspFreeMenuTexture();
	pspFreeMenuOver();
	pspFreeTitleLogo();
	pspFreeHudTextures();
	pspRendererFreeSkyTextures();
	static const char* const names[] = {
		"splash_bonelord", "splash_clanndaddy", "splash_clannfear", "splash_daedroth", "splash_hunger",
		"splash_kwamawarrior", "splash_netch", "splash_nixhound", "splash_siltstriker", "splash_skeleton",
		"splash_spherecenturion" };
	const int count = static_cast<int>(sizeof(names) / sizeof(names[0]));
	pspFreeLoadingSplash();
	for (int k = 0; k < count; ++k)
	{
		const char* name = names[(s_splashCursor + k) % count];
		const std::string path = s_dataRoot + "/art/splash/" + name + ".ptx";
		if (texImportFile(&s_splashTexture, path.c_str()))
		{
			s_splashCursor = (s_splashCursor + k + 1) % count;
			logf("loading: splash %s %dx%d", name, s_splashTexture.width, s_splashTexture.height);
			break;
		}
	}
	pspBegin2d();
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(0, 0, 0, 255));
	if (s_splashTexture.data)
	{
		// New conversions are 256x154 in a 256x256 indexed page; an old package carries 400x240 in a 512x256 page.
		// (drawn across the whole 480x272 screen: the bordered 400x240 picture left a black frame around it)
		const bool old = s_splashTexture.width >= 512;
		UiPiece full = { 0, 0, static_cast<unsigned short>(old ? 400 : 256),
			static_cast<unsigned short>(old ? 240 : 154) };
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		pspDrawUiPiece(s_splashTexture, full, 0.0f, 0.0f, 480.0f, 272.0f, 0xFFFFFFFFu);
		sceGuDisable(GU_BLEND);
	}
	else
	{
		const char* text = "LOADING";
		uiTextScaled(text, 240.0f - pspUiTextWidthScaled(text, 0.9f) * 0.5f, 120.0f, 0.9f,
			GU_RGBA(239, 211, 157, 255));
	}
	return 1;
}

extern "C" void pspCellRuntimeBeginLoad(void)
{
	const PspPendingLoad load = s_pendingLoad;
	const std::string path = s_pendingLoadPath;
	s_pendingLoad = PSP_LOAD_NONE;
	s_pendingLoadPath.clear();
	pspFreeLoadingSplash();
#if defined(MWPSP_PROFILE)
	const uint32_t loadStart = sceKernelGetSystemTimeLow();
#endif
	if (load == PSP_LOAD_START)
		pspStartGame(path.empty() ? nullptr : path.c_str());
	else if (load == PSP_LOAD_RESTART)
		restartSessionFromSave(path);
	else if (load == PSP_LOAD_TRAVEL)
		s_session.finishTravel();
#if defined(MWPSP_PROFILE)
	if (s_loaded && s_session.w.current >= 0 && static_cast<size_t>(s_session.w.current) < s_session.w.cells.size())
		logf("loading: %s finished in %.1f ms (cell %s)",
			load == PSP_LOAD_START ? "start" : load == PSP_LOAD_RESTART ? "restart" : "travel",
			(double)(sceKernelGetSystemTimeLow() - loadStart) / 1000.0, s_session.w.cellName().c_str());
#endif
}

// OpenMW focuses Load at the title when there is a save, New otherwise.
void pspTitleFocusDefault()
{
	PspMenuItem items[8];
	const int n = pspMenuItems(false, items);
	s_titleFocus = 0;
	for (int i = 0; i < n; ++i)
		if (items[i].action == PSP_MENU_LOAD && items[i].enabled)
			s_titleFocus = i;
}

static bool s_titleMusicStarted;
void pspStartTitleMusic()
{
	if (s_titleMusicStarted || s_dataRoot.empty())
		return;
	struct stat st;
	const std::string path = s_dataRoot + "/music/music_special_morrowind_title.snd";
	if (stat(path.c_str(), &st) != 0)
		return;
	logf("title music: playing");
	audioMusicPlay({ "music_special_morrowind_title.snd" }, 0.3f, false);
	s_titleMusicStarted = true;
}

// The original in-game Quit returns to the start screen rather than closing the application.
void pspBackToTitle()
{
	if (s_loaded)
	{
		s_session.shutdown();
		linearRetire();
		s_session.~Session();
		new (&s_session) Session();
	}
	s_loaded = false;
	s_bootMenu = true;
	s_titleScreen = PSP_TITLE_MAIN;
	s_titleFocus = 0;
	s_titleNotice = 0;
	s_confirmAction = -1;
	s_menuMode = 0;
	s_titleQuit = false;
	pspMenuShareSaves();
	pspLoadMenuTexture();
	pspLoadTitleLogo();
	pspTitleFocusDefault();
	s_titleMusicStarted = false;
	pspStartTitleMusic();
	logf("menu: returned to the title screen");
}

void pspUpdateOptionsInput(const PspInputSnapshot* pad, bool fromTitle);

void pspChooseTitleMenu(int action)
{
	logf("menu: title action %d", action);
	switch (action)
	{
	case PSP_MENU_NEW:
		pspRequestStartGame(nullptr);
		break;
	case PSP_MENU_LOAD:
		if (s_saveChoices.empty())
		{
			s_titleNotice = 2;
			break;
		}
		s_titleScreen = PSP_TITLE_LOAD;
		s_saveFocus = 0;
		break;
	case PSP_MENU_OPTIONS:
		s_titleScreen = PSP_TITLE_OPTIONS;
		s_optionsTab = 0;
		s_optionsFocus = 0;
		break;
	case PSP_MENU_CREDITS:
		s_titleScreen = PSP_TITLE_CREDITS;
		s_creditsScroll = 0;
		logf("menu: the original credits movie is not converted for PSP");
		break;
	case PSP_MENU_EXIT:
		s_confirmAction = PSP_MENU_EXIT;
		s_confirmFocus = 0;
		s_titleScreen = PSP_TITLE_CONFIRM;
		break;
	default:
		break;
	}
}

void pspUpdateTitle(const PspInputSnapshot* pad)
{
	if (!pad)
		return;
	if (s_titleScreen == PSP_TITLE_MAIN)
	{
		PspMenuItem items[8];
		const int n = pspMenuItems(false, items);
		if (n > 0 && (pad->pressed & PSP_CTRL_UP))
			s_titleFocus = (s_titleFocus + n - 1) % n;
		if (n > 0 && (pad->pressed & PSP_CTRL_DOWN))
			s_titleFocus = (s_titleFocus + 1) % n;
		if (n > 0 && (pad->released & PSP_CTRL_CROSS))
			pspChooseTitleMenu(items[s_titleFocus].action);
	}
	else if (s_titleScreen == PSP_TITLE_LOAD)
	{
		const int count = (int)s_saveChoices.size();
		if (count > 0 && (pad->pressed & PSP_CTRL_UP))
			s_saveFocus = (s_saveFocus + count - 1) % count;
		if (count > 0 && (pad->pressed & PSP_CTRL_DOWN))
			s_saveFocus = (s_saveFocus + 1) % count;
		if (pad->released & PSP_CTRL_CIRCLE)
			s_titleScreen = PSP_TITLE_MAIN;
		else if ((pad->released & PSP_CTRL_CROSS) && count > 0)
			pspRequestStartGame(s_saveChoices[s_saveFocus].path.c_str());
	}
	else if (s_titleScreen == PSP_TITLE_OPTIONS)
		pspUpdateOptionsInput(pad, true);
	else if (s_titleScreen == PSP_TITLE_CREDITS)
	{
		if (pad->released & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE))
			s_titleScreen = PSP_TITLE_MAIN;
	}
	else if (s_titleScreen == PSP_TITLE_CONFIRM)
	{
		if (pad->pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT | PSP_CTRL_UP | PSP_CTRL_DOWN))
			s_confirmFocus = 1 - s_confirmFocus;
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			s_confirmAction = -1;
			s_titleScreen = PSP_TITLE_MAIN;
		}
		else if (pad->released & PSP_CTRL_CROSS)
		{
			if (s_confirmFocus == 0)
			{
				s_confirmAction = -1;
				s_titleScreen = PSP_TITLE_MAIN;
			}
			else if (s_confirmAction == PSP_MENU_EXIT)
			{
				s_confirmAction = -1;
				s_titleQuit = true;
			}
		}
	}
}

void pspUpdateOptionsInput(const PspInputSnapshot* pad, bool fromTitle)
{
	const int count = pspOptionRows(s_optionsTab);
	if (pad->pressed & PSP_CTRL_LTRIGGER)
	{
		s_optionsTab = (s_optionsTab + 3) % 4;
		s_optionsFocus = std::min(s_optionsFocus, pspOptionRows(s_optionsTab) - 1);
	}
	else if (pad->pressed & PSP_CTRL_RTRIGGER)
	{
		s_optionsTab = (s_optionsTab + 1) % 4;
		s_optionsFocus = std::min(s_optionsFocus, pspOptionRows(s_optionsTab) - 1);
	}
	else if (count > 0 && (pad->pressed & PSP_CTRL_UP))
		s_optionsFocus = (s_optionsFocus + count - 1) % count;
	else if (count > 0 && (pad->pressed & PSP_CTRL_DOWN))
		s_optionsFocus = (s_optionsFocus + 1) % count;
	else if (pad->pressed & PSP_CTRL_LEFT)
		pspChangeOption(s_session, -1);
	else if (pad->pressed & PSP_CTRL_RIGHT)
		pspChangeOption(s_session, 1);
	else if (pad->released & PSP_CTRL_CROSS)
		pspChangeOption(s_session, 1);
	else if (pad->released & PSP_CTRL_SQUARE)
		pspDefaultOptions(s_session);
	else if (pad->released & PSP_CTRL_CIRCLE)
	{
		if (fromTitle)
			s_titleScreen = PSP_TITLE_MAIN;
		else
		{
			s_session.closeScreen();
			s_session.openScreen(SCR_GAMEMENU);
			pspLoadMenuTexture();
		}
	}
}

extern "C" int pspCellRuntimeInit(const char* dataRoot, const char* cellFile)
{
	// 0 means no package manifest (the bootstrap may run its synthetic renderer fixture);
	// -1 means a package exists but is invalid or could not start, so the caller must fail closed.
	if (s_loaded || !dataRoot || !cellFile)
		return -1;
	const std::string manifestPath = std::string(dataRoot) + "/manifest.json";
	FILE* manifest = std::fopen(manifestPath.c_str(), "rb");
	if (!manifest)
		return 0;
	std::fclose(manifest);
	if (!pspAssetManifestValid(dataRoot))
		return -1;
	s_bookText.clear();
	s_bookKey.clear();
	s_bookPages.clear();
	s_scrollLines.clear();
	s_dataRoot = dataRoot;
	s_startCell = cellFile;
	s_nameBuffer.clear();
	s_nameCursor = 0;
	s_session.dataDir = s_dataRoot.c_str();
	// Leave a contiguous MiB for neighbour collision after ext_m2_m10. At 1536 KiB,
	// fragmented reloads failed the existing cellLoadHasRoom check despite ample total
	// free space. This arena and the GE-aligned texture allocations share one heap.
	cellArenaInit(1664u << 10);
	// (before the cell: the water surface's frames need 164 KB and after a cell there are tens of KB free)
	pspRendererLoadWaterFrames(dataRoot);
	pspRendererLoadWeatherTextures(dataRoot);
	consoleProfileInit(false, pspHeapFreeBytes());
	if (!audioInit(dataRoot))
	{
		pspLogf("PSP audio initialization failed; refusing a silent game session");
		return -1;
	}
	s_runtimeInitialized = true;
	s_audioReportAt = sceKernelGetSystemTimeLow();
#if MWPSP_BOOT_MENU
	// The original title screen comes before a game. Verification builds that drive a start cell directly set
	// MWPSP_BOOT_MENU=0; the release/default build starts here.
	s_loaded = false;
	s_bootMenu = true;
	s_titleScreen = PSP_TITLE_MAIN;
	s_titleNotice = 0;
	s_confirmAction = -1;
	pspMenuShareSaves();
	pspLoadMenuTexture();
	pspLoadTitleLogo();
	pspTitleFocusDefault();
	pspStartTitleMusic();
	logf("psp runtime: original main menu ready (%d saves)", (int)s_saveChoices.size());
	return 2;
#else
	if (!s_session.start(dataRoot, cellFile))
	{
		s_session.shutdown();
		audioExit();
		pspRendererFreeWaterFrames();
		pspRendererFreeCausticFrames();
		pspRendererFreeWeatherTextures();
		pspRendererFreeSkyTextures();
		distantFree();
		linearRetire();
		s_runtimeInitialized = false;
		return -1;
	}
#if defined(MWPSP_CHARGEN_DONE)
	// (a verification build: character generation is over, so the scripts that lock the world during it - the census
	// office's doors among them - behave as they do for a player who has finished it. Never in a normal build)
	s_session.w.globals["chargenstate"] = -1.0f;
	logf("psp runtime: MWPSP_CHARGEN_DONE, chargen state -1 (the office doors unlock)");
#endif
	pspInputSetDeadZone(g_stickZonePct / 100.0f);
	s_session.vm.load(s_session.w);
	s_session.warmWeapon();
	s_loaded = true;
	s_bootMenu = false;
	return 1;
#endif
}

extern "C" int pspCellRuntimeUpdate(const PspInputSnapshot* pad, float dt)
{
	if (!pad)
		return 0;
	pspUiThemeTick();
	if (!s_loaded)
	{
		pspUpdateTitle(pad);
		audioUpdate();         // the title music streams while no session updates yet
		pspUiThemeTick();      // a sub-screen opened this frame gets its textures before the draw
		return 1;
	}
	s_quickKeyOverview = (pad->held & PSP_CTRL_SELECT) != 0 && s_session.screen == SCR_NONE
		&& s_session.messages.empty() && !s_session.menuOpen() && !s_session.wantName;
	const Screen screenBeforeFrame = s_session.screen;
	if (pspRendererCausticWanted())
		pspRendererLoadCausticFrames(s_dataRoot.c_str());
	// Preload the few item meshes that dropped objects and ammo projectiles reach for first, so their first use
	// does not read a piece during the draw. Bounded: missing ids are skipped and each piece stays in vm.pieces.
	{
		static bool preloadedItems = false;
		if (!preloadedItems && s_session.vm.ready)
		{
			preloadedItems = true;
			static const char* const commonItems[] = { "iron dagger", "iron arrow" };
#if defined(MWPSP_PROFILE)
			const size_t before = linearSpaceFree();
#endif
			int loaded = 0;
			for (const char* id : commonItems)
			{
				const FpItem* item = s_session.w.game.firstPersonItem(s_session.w.game.modelId(id));
				if (!item || item->model.empty())
					continue;
				if (s_session.vm.piece(s_session.w, item->model))
					++loaded;
			}
#if defined(MWPSP_PROFILE)
			logf("viewmodel: preloaded %d common item pieces (linear free %u -> %u KB)", loaded,
				static_cast<unsigned>(before / 1024), static_cast<unsigned>(linearSpaceFree() / 1024));
#endif
			(void)loaded;
		}
	}
#if defined(MWPSP_AUTOINPUT)
	// Verification route: host0:/mwpsp-force-worlditem.txt drops an item at the player's feet and launches an arrow
	// ahead, exercising dropped-item/projectile mesh drawing (AUTOINPUT builds only; never saved/released).
	static bool forceWorldItemTried = false;
	if (!forceWorldItemTried)
	{
		forceWorldItemTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-worlditem.txt", "r"))
		{
			fclose(f);
			const World& cw = s_session.w;
			InventoryItem dropped{};
			dropped.id = "iron dagger";
			dropped.count = 1;
			const int dropRef = s_session.w.dropItemAt(dropped, cw.player.feet, cw.player.yaw, 180.0f);
			Projectile shot{};
			shot.item = "iron arrow";
			shot.pos[0] = cw.player.feet[0] + std::sin(cw.player.yaw) * 160.0f;
			shot.pos[1] = cw.player.feet[1] + std::cos(cw.player.yaw) * 160.0f;
			shot.pos[2] = cw.player.feet[2] + 80.0f;
			shot.vel[0] = std::sin(cw.player.yaw) * 600.0f;
			shot.vel[1] = std::cos(cw.player.yaw) * 600.0f;
			shot.vel[2] = 40.0f;
			shot.life = 6.0f;
			s_session.projectiles.push_back(shot);
			Projectile spellShot{};
			spellShot.pos[0] = cw.player.feet[0] + std::sin(cw.player.yaw) * 200.0f;
			spellShot.pos[1] = cw.player.feet[1] + std::cos(cw.player.yaw) * 200.0f;
			spellShot.pos[2] = cw.player.feet[2] + 110.0f;
			spellShot.vel[0] = std::sin(cw.player.yaw) * 600.0f;
			spellShot.vel[1] = std::cos(cw.player.yaw) * 600.0f;
			spellShot.vel[2] = 40.0f;
			spellShot.life = 6.0f;
			spellShot.glow = 0xFF4080FFu;
			s_session.projectiles.push_back(spellShot);
			Projectile pieceBolt{};
			pieceBolt.pos[0] = cw.player.feet[0] + std::sin(cw.player.yaw + 0.15f) * 240.0f;
			pieceBolt.pos[1] = cw.player.feet[1] + std::cos(cw.player.yaw + 0.15f) * 240.0f;
			pieceBolt.pos[2] = cw.player.feet[2] + 120.0f;
			pieceBolt.vel[0] = std::sin(cw.player.yaw) * 500.0f;
			pieceBolt.vel[1] = std::cos(cw.player.yaw) * 500.0f;
			pieceBolt.vel[2] = 30.0f;
			pieceBolt.life = 3.0f;
			pieceBolt.spell = "fire";
			pieceBolt.bolt = "pfx_destructbolt_auto";
			pieceBolt.boltEffect = 14;
			pieceBolt.glow = 0xFF4080FFu;
			s_session.projectiles.push_back(pieceBolt);
			logf("psp runtime: force-worlditem dropped ref %d, projectile %s, glow bolt and modelled bolt at %.0f %.0f %.0f", dropRef,
				shot.item.c_str(), (double)shot.pos[0], (double)shot.pos[1], (double)shot.pos[2]);
		}
	}
	// AUTOINPUT only. An empty hook runs once. A single digit 2..4 repeats after the
	// previous reload has had time to draw and report its settled cell memory.
	static bool forceSaveLoadTried = false;
	static int reloadsLeft = 0;
	static float reloadDelay = 1.0f; // let host0 setup state apply before the first verification save
	if (!forceSaveLoadTried)
	{
		forceSaveLoadTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-save-load.txt", "r"))
		{
			const int digit = fgetc(f);
			fclose(f);
			reloadsLeft = digit >= '2' && digit <= '4' ? digit - '0' : 1;
			logf("psp runtime: force-save-load armed");
		}
	}
	if (reloadsLeft && reloadDelay > 0.0f)
		reloadDelay -= dt;
	if (reloadsLeft && reloadDelay <= 0.0f && s_loaded && s_session.screen == SCR_NONE && s_session.messages.empty()
		&& !s_session.dlg.open && !pspCellRuntimeLoadingPending())
	{
		--reloadsLeft;
		reloadDelay = 2.5f;
		if (pspPerformSave())
		{
			const std::string path = s_ownedSavePath;
			logf("psp runtime: force-save-load reloading %s", path.c_str());
			pspRequestStartGame(path.c_str());
		}
		else
		{
			reloadsLeft = 0;
			logf("psp runtime: force-save-load save failed");
		}
	}
	// Verification route: host0:/mwpsp-force-light.txt equips a light item (default light_com_lantern_01_128) so the
	// carried-light path can be captured (AUTOINPUT builds only; never saved and never in a release build).
	static bool forceLightTried = false;
	if (!forceLightTried)
	{
		forceLightTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-light.txt", "r"))
		{
			char id[64] = {};
			if (!fgets(id, sizeof(id), f) || !id[0] || id[0] == '\n' || id[0] == '\r')
				std::snprintf(id, sizeof(id), "light_com_lantern_01_128");
			size_t len = std::strlen(id);
			while (len && (id[len - 1] == '\n' || id[len - 1] == '\r' || id[len - 1] == ' '))
				id[--len] = 0;
			fclose(f);
			const Object* object = s_session.w.game.object(std::string(id));
			if (object && object->recType == REC_LIGH && object->lightRadius > 0)
			{
				for (InventoryItem& item : s_session.w.inventory)
					if (item.equipped)
					{
						const Object* worn = s_session.w.game.object(item);
						if (worn && worn->recType == REC_LIGH)
							item.equipped = false;
					}
				InventoryItem item{};
				item.id = id;
				item.count = 1;
				item.equipped = true;
				s_session.w.inventory.push_back(item);
				logf("psp runtime: force-light %s (radius %d, colour %u,%u,%u)", id, object->lightRadius,
					(unsigned)object->lightColor[0], (unsigned)object->lightColor[1], (unsigned)object->lightColor[2]);
			}
			else
				logf("psp runtime: force-light %s unavailable", id);
		}
	}
	// Verification route: host0:/mwpsp-force-werewolf.txt turns the player into a werewolf (or back with "0") so the
	// werewolf view/claw/HUD path can be captured (AUTOINPUT builds only; never saved/released).
	static bool forceWerewolfTried = false;
	if (!forceWerewolfTried)
	{
		forceWerewolfTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-werewolf.txt", "r"))
		{
			int on = 1;
			if (fscanf(f, "%d", &on) != 1)
				on = 1;
			fclose(f);
			s_session.w.setWerewolf(-1, on != 0);
			logf("psp runtime: force-werewolf %s", on ? "on" : "off");
		}
	}
	// Verification route: host0:/mwpsp-force-nighteye.txt adds a Night Eye active effect (magnitude 0..100, default
	// 100) to the player so the Night Eye ambient path can be captured (AUTOINPUT builds only; never saved/released).
	static bool forceNightEyeTried = false;
	if (!forceNightEyeTried)
	{
		forceNightEyeTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-nighteye.txt", "r"))
		{
			float magnitude = 100.0f;
			if (fscanf(f, "%f", &magnitude) != 1)
				magnitude = 100.0f;
			fclose(f);
			magnitude = std::max(0.0f, std::min(100.0f, magnitude));
			ActiveEffect effect{};
			effect.effect = 43;                 // EFF_NIGHT_EYE
			effect.attribute = -1;
			effect.skill = -1;
			effect.magnitude = magnitude;
			effect.remaining = 3600.0f;
			effect.source = "mwpsp verification";
			s_session.w.effects.push_back(effect);
			logf("psp runtime: force-nighteye magnitude %.0f", (double)magnitude);
		}
	}
	// Verification route: host0:/mwpsp-force-detect.txt adds detection active effect(s) (creature, magic, key, or
	// all; magnitude 0..100, default 100) so the PSP map/HUD detection markers can be captured (AUTOINPUT only).
#if defined(MWPSP_AUTOINPUT)
	static bool forceDetectTried = false;
	if (!forceDetectTried)
	{
		forceDetectTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-detect.txt", "r"))
		{
			char text[64] = {};
			if (!fgets(text, sizeof(text), f))
				text[0] = 0;
			fclose(f);
			for (char& c : text)
				c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			float magnitude = 100.0f;
			char* number = std::strpbrk(text, "0123456789");
			if (number)
				magnitude = static_cast<float>(std::atof(number));
			magnitude = std::max(0.0f, std::min(100.0f, magnitude));
			const bool all = std::strstr(text, "all") != nullptr;
			const struct { const char* name; int effect; bool on; } detects[3] = {
				{ "creature", 64, all || std::strstr(text, "creature") || std::strstr(text, "animal") },
				{ "magic", 65, all || std::strstr(text, "magic") || std::strstr(text, "enchant") },
				{ "key", 66, all || std::strstr(text, "key") }
			};
			for (const auto& detect : detects)
				if (detect.on)
				{
					ActiveEffect effect{};
					effect.effect = detect.effect;
					effect.attribute = -1;
					effect.skill = -1;
					effect.magnitude = magnitude;
					effect.remaining = 3600.0f;
					effect.source = "mwpsp verification";
					s_session.w.effects.push_back(effect);
					logf("psp runtime: force-detect %s magnitude %.0f", detect.name, (double)magnitude);
				}
		}
	}
#endif
	// Verification route: a file in the run root makes the converted test save a finished character (the menus open
	// and the hands are out), because those saves were made during character generation.
	static int forcePlay = -1;
	if (forcePlay < 0)
	{
		forcePlay = 0;
		if (FILE* f = fopen("host0:/mwpsp-force-play.txt", "r"))
		{
			fclose(f);
			forcePlay = 1;
			logf("psp runtime: force-play file: menus enabled, weapon drawn");
		}
	}
	// Verification route: a screen named in host0:/mwpsp-force-screen.txt opens once, so a screen whose controller
	// shortcut is not wired yet can still be rendered and captured (AUTOINPUT builds only).
	// Verification route: host0:/mwpsp-force-hour.txt holds a game hour (0..24) for day/night sky captures
	// (AUTOINPUT builds only; never saved and never in a release build).
	static float forceHour = -1.0f;
	static bool forceHourTried = false;
	if (!forceHourTried)
	{
		forceHourTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-hour.txt", "r"))
		{
			char text[32] = {};
			if (fgets(text, sizeof(text), f))
			{
				forceHour = static_cast<float>(std::atof(text));
				logf("psp runtime: force-hour %.2f", (double)forceHour);
			}
			fclose(f);
		}
	}
	// Verification route: host0:/mwpsp-force-weather.txt forces one converted weather by name or REGN index
	// (AUTOINPUT builds only; never saved and never in a release build).
	static int forceWeather = -2;
	if (forceWeather == -2)
	{
		forceWeather = -1;
		if (FILE* f = fopen("host0:/mwpsp-force-weather.txt", "r"))
		{
			char name[32] = {};
			if (fgets(name, sizeof(name), f))
			{
				for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
				int index = -1;
				if (name[0] >= '0' && name[0] <= '9')
					index = std::atoi(name);
				else if (std::strstr(name, "thunder")) index = WEATHER_THUNDER;
				else if (std::strstr(name, "ash")) index = WEATHER_ASH;
				else if (std::strstr(name, "blight")) index = WEATHER_BLIGHT;
				else if (std::strstr(name, "blizzard")) index = WEATHER_BLIZZARD;
				else if (std::strstr(name, "snow")) index = WEATHER_SNOW;
				else if (std::strstr(name, "rain")) index = WEATHER_RAIN;
				else if (std::strstr(name, "overcast")) index = WEATHER_OVERCAST;
				else if (std::strstr(name, "fog")) index = WEATHER_FOGGY;
				else if (std::strstr(name, "cloud")) index = WEATHER_CLOUDY;
				else if (std::strstr(name, "clear")) index = WEATHER_CLEAR;
				if (index >= 0 && index <= WEATHER_BLIZZARD)
				{
					forceWeather = index;
					logf("psp runtime: force-weather %s -> %d", name[0] ? name : "?", index);
				}
			}
			fclose(f);
		}
	}
	static bool forceTrimTried = false;
	static bool forceTrimArmed = false;
	static std::size_t forceTrimObjects = 0, forceTrimActors = 0;
	if (!forceTrimTried)
	{
		forceTrimTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-trim.txt", "r"))
		{
			unsigned long objects = 0, actors = 0;
			if (fscanf(f, "%lu %lu", &objects, &actors) != 2)
				objects = actors = 0;
			fclose(f);
			forceTrimObjects = objects;
			forceTrimActors = actors;
			forceTrimArmed = true;
		}
	}
	if (forceTrimArmed && s_loaded && s_session.w.current >= 0
		&& !s_session.w.cells[s_session.w.current].interior)
	{
		forceTrimArmed = false;
		logf("psp runtime: force-trim budgets %zu objects, %zu actors", forceTrimObjects, forceTrimActors);
		s_session.w.trimStreamedDefinitions(forceTrimObjects, forceTrimActors);
	}
	static int forceScreen = -1;
	static bool forceScreenAfterTravel = false;
	static bool forceDialogue = false;
	static bool forceBook = false;
	static bool forceBookScroll = false;
	static std::string forceBookItem;
	static bool forceScreenTried = false;
	if (!forceScreenTried)
	{
		forceScreenTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-screen.txt", "r"))
		{
			char name[32] = {};
			if (fgets(name, sizeof(name), f))
			{
				for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
				if (std::strstr(name, "race-after-travel"))
				{
					forceScreen = SCR_RACE;
					forceScreenAfterTravel = true;
				}
				else if (std::strstr(name, "race")) forceScreen = SCR_RACE;
				else if (std::strstr(name, "stats")) forceScreen = SCR_STATS;
				else if (std::strstr(name, "birth")) forceScreen = SCR_BIRTH;
				else if (std::strstr(name, "class create") || std::strstr(name, "classcreate"))
					forceScreen = SCR_CLASS_CREATE;
				else if (std::strstr(name, "class list") || std::strstr(name, "classlist"))
					forceScreen = SCR_CLASS_LIST;
				else if (std::strstr(name, "method"))
					forceScreen = SCR_CLASS_METHOD;
				else if (std::strstr(name, "quiz"))
					forceScreen = SCR_CLASS_QUIZ;
				else if (std::strstr(name, "class result") || std::strstr(name, "classresult"))
					forceScreen = SCR_CLASS_RESULT;
				else if (std::strstr(name, "review"))
					forceScreen = SCR_REVIEW;
				else if (std::strstr(name, "enchant"))
					forceScreen = SCR_ENCHANT;
				else if (std::strstr(name, "spellmake"))
					forceScreen = SCR_SPELLMAKE;
				else if (std::strstr(name, "magic")) forceScreen = SCR_MAGIC;
				else if (std::strstr(name, "map")) forceScreen = SCR_MAP;
				else if (std::strstr(name, "dialog")) forceDialogue = true;
				else if (std::strstr(name, "journal")) forceScreen = SCR_JOURNAL;
				else if (std::strstr(name, "inventory")) forceScreen = SCR_INVENTORY;
				else if (std::strstr(name, "options")) forceScreen = SCR_OPTIONS;
				else if (std::strstr(name, "levelup") || std::strstr(name, "level up"))
					forceScreen = SCR_LEVELUP;
				else if (std::strstr(name, "arrest")) forceScreen = SCR_ARREST;
				else if (std::strstr(name, "rest") || std::strstr(name, "wait"))
					forceScreen = SCR_REST;
				else if (std::strstr(name, "death")) forceScreen = SCR_DEATH;
				else if (std::strstr(name, "end")) forceScreen = SCR_END;
				else if (std::strncmp(name, "scroll ", 7) == 0 || std::strncmp(name, "book ", 5) == 0)
				{
					const char* item = name[0] == 's' ? name + 7 : name + 5;
					while (*item == ' ' || *item == '\t') ++item;
					size_t length = std::strlen(item);
					while (length && (item[length - 1] == '\n' || item[length - 1] == '\r' || item[length - 1] == ' '))
						--length;
					forceBookItem.assign(item, length);
					forceBook = true;
					forceBookScroll = name[0] == 's';
				}
				else if (std::strstr(name, "scroll")) { forceBook = true; forceBookScroll = true; }
				else if (std::strstr(name, "book")) forceBook = true;
				logf("psp runtime: force-screen %s -> %d%s%s", name, forceScreen,
					forceBookItem.empty() ? "" : " book item ", forceBookItem.c_str());
			}
			fclose(f);
		}
		if (FILE* f = fopen("host0:/mwpsp-force-door.txt", "r"))
		{
			char door[64] = {};
			while (fgets(door, sizeof(door), f))
			{
				size_t len = std::strlen(door);
				while (len && (door[len - 1] == '\n' || door[len - 1] == '\r' || door[len - 1] == ' '))
					door[--len] = 0;
				if (len)
					s_forceDoors.emplace_back(door);
			}
			fclose(f);
			for (const std::string& id : s_forceDoors)
				logf("psp runtime: force-door %s", id.c_str());
		}
		// Verification route: host0:/mwpsp-force-mapnote.txt adds one Tribunal map note at the player's spot in the
		// current cell, so the HUD/map note markers can be captured (AUTOINPUT builds only; never saved). A short
		// delay: an exterior's feet are re-placed after the cell loads, and the note must sit where the player stands.
		if (FILE* f = fopen("host0:/mwpsp-force-mapnote.txt", "r"))
		{
			fclose(f);
			s_forceMapNoteDelay = 90;
		}
	}
	static bool forceMapNoteTried;
	if (!forceMapNoteTried && s_forceMapNoteDelay > 0 && --s_forceMapNoteDelay == 0)
	{
		forceMapNoteTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-mapnote.txt", "r"))
		{
			char text[64] = {};
			if (!fgets(text, sizeof(text), f) || !text[0])
				std::snprintf(text, sizeof(text), "Test note");
			fclose(f);
			size_t len = std::strlen(text);
			while (len && (text[len - 1] == '\n' || text[len - 1] == '\r' || text[len - 1] == ' '))
				text[--len] = 0;
			World& world = s_session.w;
			const bool interior = world.current >= 0 && world.cells[world.current].interior;
			World::MapNote note;
			note.cell = interior ? lower(world.cells[world.current].name) : std::string();
			note.x = world.player.feet[0];
			note.y = world.player.feet[1];
			note.text = text[0] ? text : "Test note";
			world.mapNotes.push_back(note);
			logf("map: note marker \"%s\" at %.1f %.1f (cell %s)", note.text.c_str(), (double)note.x,
				(double)note.y, note.cell.empty() ? "outdoors" : note.cell.c_str());
		}
	}
	const bool forceScreenReady = !forceScreenAfterTravel
		|| (s_session.w.current >= 0 && !s_session.w.cells[s_session.w.current].interior);
	if (forceScreen >= 0 && forceScreenReady && s_session.screen == SCR_NONE && s_session.messages.empty() && !s_session.dlg.open)
	{
		// (a pending name panel would cover the forced screen)
		if (s_session.wantName)
		{
			s_session.setName("Test");
			s_session.wantName = false;
		}
		if (forceScreen == SCR_RACE && forceScreenAfterTravel)
			s_session.pendingMenus.push_back(SMENU_RACE);     // (the real CharGenRaceNPC path: openPendingMenu next frame)
		else
			s_session.openScreen(static_cast<Screen>(forceScreen));
		forceScreen = -2;
	}
	// Verification route: open a dialogue with the first live actor of the cell (AUTOINPUT builds only).
	if (forceDialogue && s_session.screen == SCR_NONE && s_session.messages.empty() && !s_session.dlg.open
		&& s_session.w.current >= 0)
	{
		forceDialogue = false;
		for (size_t i = 0; i < s_session.w.refs.size(); ++i)
		{
			const Ref& r = s_session.w.refs[i];
			if (r.actor >= 0 && r.healthMax > 0.0f && r.visible())
			{
				s_session.playerActivate(static_cast<int>(i));
				logf("force-dialogue: %s ref %d", r.id.str().c_str(), static_cast<int>(i));
				break;
			}
		}
	}
	if (forceBook && s_session.screen == SCR_NONE && s_session.messages.empty() && !s_session.dlg.open)
	{
		// The reading screen needs a real book object, not just a Screen value: use the first readable book in the cell,
		// else one carried in the inventory.
		forceBook = false;
		int ref = -1;
		std::string item;
		for (int pass = 0; pass < 2 && ref < 0; ++pass)
		{
			const bool wantScroll = forceBookScroll ? pass == 0 : pass == 1;
			for (size_t i = 0; i < s_session.w.refs.size(); ++i)
			{
				const Ref& r = s_session.w.refs[i];
				if (!r.obj || !r.visible() || r.obj->recType != REC_BOOK || r.obj->text.str().empty())
					continue;
				if (wantScroll != r.obj->scroll)
					continue;
				ref = static_cast<int>(i);
				break;
			}
		}
		if (ref < 0)
			for (const InventoryItem& it : s_session.w.inventory)
			{
				const Object* object = s_session.w.game.object(it.id);
				if (object && object->recType == REC_BOOK && !object->text.str().empty())
				{
					item = it.id;
					break;
				}
			}
		if (!forceBookItem.empty())
		{
			ref = -1;
			item = forceBookItem;
		}
		if (ref >= 0 || !item.empty())
		{
			s_session.bookRef = ref;
			s_session.bookItem = item;
			s_session.bookFromItems = ref < 0;
			s_bookText.clear();
			s_bookKey.clear();
			s_bookPages.clear();
	s_scrollLines.clear();
			s_session.openScreen(SCR_BOOK);
			logf("force-book: %s ref %d", ref >= 0 ? s_session.w.refs[ref].obj->id.str().c_str() : item.c_str(), ref);
		}
		else
			logf("force-book: no readable book in the cell or inventory");
	}
	// Verification route: host0:/mwpsp-force-message.txt shows a script-style message box (long text unless "short")
	// so the message chrome/wrapping/scrollbar can be captured (AUTOINPUT builds only; never saved/released).
	static bool forceMessageTried = false;
	if (!forceMessageTried)
	{
		forceMessageTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-message.txt", "r"))
		{
			char kind[32] = {};
			if (!fgets(kind, sizeof(kind), f))
				kind[0] = 0;
			fclose(f);
			const bool shortMessage = std::strstr(kind, "short") != nullptr;
			MessageState message{};
			message.fromScript = true;
			if (shortMessage)
			{
				message.text = "Do you wish to continue?";
				message.buttons = { "Yes", "No" };
			}
			else
			{
				message.text = "These are the directions Caius Cosades gave you. Travel south from Seyda Neen to Balmora, "
					"find the South Wall Cornerclub, and ask for Caius Cosades. He lives upstairs. The journey is long, "
					"and the roads are dangerous, so bring food, weapons, and restore your health before leaving. ";
				message.text += message.text;
				message.buttons = { "Accept", "Decline" };
			}
			s_session.messages.push_back(message);
			logf("psp runtime: force-message %s", shortMessage ? "short" : "long");
		}
	}
	// Verification route: host0:/mwpsp-force-hudfx.txt keeps one hit indicator and the hurt flash on screen so the two
	// shared HUD behaviours can be captured (AUTOINPUT builds only).
	static bool forceHudFxTried = false, forceHudFx = false;
	if (!forceHudFxTried)
	{
		forceHudFxTried = true;
		if (FILE* f = fopen("host0:/mwpsp-force-hudfx.txt", "r"))
		{
			fclose(f);
			forceHudFx = true;
			logf("psp runtime: force-hudfx: hit indicator and hurt flash on");
		}
	}
	if (forceHudFx)
	{
		s_session.hitIndicators = true;      // (the option is off by default, as MW3DS's is)
		if (s_session.hurtFlash < 0.5f)
			s_session.hurtFlash = 0.8f;
		if (s_session.indicators.empty())
			s_session.addIndicator("-12", 0xE04030);
	}
	if (forcePlay)
	{
		s_forcePlay = true;
		s_session.w.menusEnabled |= MENU_INVENTORY | MENU_MAGIC | MENU_MAP | MENU_REST | MENU_STATS;
		s_session.weaponDrawn = true;
		s_session.sheatheTimer = 0.0f;
		s_session.vm.action = VM_IDLE;
		if (s_session.w.stats.selectedSpell.empty())
			for (const auto& spell : s_session.w.game.spells)
				if (spell.second.type == 0 && spell.second.cost > 0)
				{
					s_session.w.stats.selectedSpell = spell.first;
					break;
				}
		if (s_forceHudTarget < 0)
			for (size_t i = 0; i < s_session.w.refs.size(); ++i)
			{
				const Ref& ref = s_session.w.refs[i];
				if (ref.actor >= 0 && ref.healthMax > 0.0f && ref.health > 0.0f)
				{
					s_forceHudTarget = static_cast<int>(i);
					break;
				}
			}
		// Exercise the weapon charge bar too: equip the first enchanted weapon in the data (verification only).
		bool enchantedEquipped = false;
		for (const InventoryItem& item : s_session.w.inventory)
			if (item.equipped)
			{
				const Object* object = s_session.w.game.object(item);
				if (object && object->recType == REC_WEAP && !object->ench.empty())
					enchantedEquipped = true;
			}
		if (!enchantedEquipped)
			for (const auto& entry : s_session.w.game.objects)
			{
				const Object& object = entry.second;
				if (object.recType != REC_WEAP || object.ench.empty() || object.subtype < 0
					|| object.subtype >= WEAP_ARROW)
					continue;
				auto enchantment = s_session.w.game.spells.find(object.ench.str());
				if (enchantment == s_session.w.game.spells.end() || enchantment->second.charge <= 0)
					continue;       // constant effects have no charge bar
				for (InventoryItem& other : s_session.w.inventory)
					if (other.equipped)
					{
						const Object* worn = s_session.w.game.object(other);
						if (worn && worn->recType == REC_WEAP)
							other.equipped = false;
					}
				InventoryItem item{};
				item.id = entry.first.str();
				item.count = 1;
				item.equipped = true;
				s_session.w.inventory.push_back(item);
				break;
			}
	}
#endif
	const uint32_t audioReportNow = sceKernelGetSystemTimeLow();
	if ((uint32_t)(audioReportNow - s_audioReportAt) >= 1000000U)
	{
		logf("audio: streamed playback underruns=%lu", static_cast<unsigned long>(pspAudioStreamUnderruns()));
		if (s_loaded && s_session.w.current >= 0 && static_cast<size_t>(s_session.w.current) < s_session.w.cells.size())
			logf("state: cell %s feet %.0f %.0f %.0f yaw %.2f heap free %u KB",
				s_session.w.cellName().c_str(), (double)s_session.w.player.feet[0],
				(double)s_session.w.player.feet[1], (double)s_session.w.player.feet[2],
				(double)s_session.w.player.yaw, static_cast<unsigned>(mallinfo().fordblks / 1024));
		s_audioReportAt = audioReportNow;
	}
	if (s_session.screen == SCR_AUDIO || s_session.screen == SCR_DISPLAY || s_session.screen == SCR_LOOK)
	{
		s_optionsTab = s_session.screen == SCR_AUDIO ? 1 : s_session.screen == SCR_DISPLAY ? 2 : 3;
		s_optionsFocus = 0;
		s_session.screen = SCR_OPTIONS;
	}
	if (s_session.screen == SCR_DEATH)
	{
		if (!s_deathScreenActive)
		{
			s_deathFocus = 0;
			s_deathScreenActive = true;
		}
	}
	else
		s_deathScreenActive = false;
	const float step = std::max(0.0f, std::min(dt, 0.1f));
	if ((pad->pressed & PSP_CTRL_START) && s_session.messages.empty())
	{
		const bool wasOpen = s_session.screen == SCR_GAMEMENU;
		s_session.toggleGameMenu();
		if (s_session.screen == SCR_GAMEMENU && !wasOpen)
		{
			s_menuFocus = 0;
			s_titleFocus = 0;
			s_menuMode = 0;
			s_menuNotice = false;
			s_confirmAction = -1;
			s_hubBack = false;
			const unsigned cacheBefore = audioCacheBytes();
			audioCacheTrim();
			// (the paused menu replaces the HUD: return its small loaded textures/tiles while the menu atlas/font are up;
			// they are all lazily loaded again when play resumes or a screen needs them)
			pspFreeHudTextures();
			pspFreeIconPages();
			pspFreeBookArt();
			logf("menu: freed HUD/audio textures (audio %u -> %u KB)", cacheBefore / 1024, audioCacheBytes() / 1024);
			pspMenuShareSaves();
			pspLoadMenuTexture();
			logf("menu: game menu opened (%d saves, %s buttons)", (int)s_saveChoices.size(),
				s_menuTextureOk ? "original art" : "text");
		}
		else if (wasOpen && s_session.screen != SCR_GAMEMENU)
			s_menuMode = 0;
	}
	const bool menu = s_session.menuOpen() || s_session.wantName;
	const float lookScale = g_lookSpeed / 100.0f;
	static const unsigned int bindMasks[5] = { static_cast<unsigned>(PSP_CTRL_CROSS),
		static_cast<unsigned>(PSP_CTRL_CIRCLE), static_cast<unsigned>(PSP_CTRL_SQUARE),
		static_cast<unsigned>(PSP_CTRL_TRIANGLE), static_cast<unsigned>(PSP_CTRL_SELECT) };
	auto bindMask = [&](int index) { return bindMasks[std::max(0, std::min(4, index))]; };
	const PspGameplayInputOptions options = { lookScale, lookScale, g_invertY ? 1 : 0,
		bindMask(g_pspBindUse), bindMask(g_pspBindCast), bindMask(g_pspBindReady),
		bindMask(g_pspBindJump), bindMask(g_pspBindPov) };
	PlayerInput actions = pspGameplayReadInput(&s_inputState, pad, step, menu, &options);
	if (!s_session.messages.empty())
	{
		// The game's own message boxes (a script's tutorial text, mostly): a modal answer, so the world waits
		const MessageState& message = s_session.messages.front();
		const int count = static_cast<int>(message.buttons.size());
		if (pad->pressed & PSP_CTRL_LTRIGGER)
			s_messageScroll = std::max(0, s_messageScroll - 1);
		if (pad->pressed & PSP_CTRL_RTRIGGER)
			++s_messageScroll;
		bool answered = false;
		int answer = 0;
		if (count > 0)
		{
			if (pad->pressed & (PSP_CTRL_RIGHT | PSP_CTRL_DOWN))
				s_messageFocus = (s_messageFocus + 1) % count;
			if (pad->pressed & (PSP_CTRL_LEFT | PSP_CTRL_UP))
				s_messageFocus = (s_messageFocus + count - 1) % count;
			if (s_messageFocus >= count)
				s_messageFocus = 0;
			if (pad->released & PSP_CTRL_CROSS)
			{
				answered = true;
				answer = s_messageFocus;
			}
		}
		else if ((pad->released & PSP_CTRL_CROSS) || (pad->released & PSP_CTRL_CIRCLE))
			answered = true;
		if (answered)
		{
			if (message.fromScript)
				s_session.buttonPressed = answer;
			s_session.messages.erase(s_session.messages.begin());
			s_messageFocus = 0;
			s_messageScroll = 0;
		}
		actions = PlayerInput{};
	}
	else if (!pspScreenImplemented(s_session.screen))
	{
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			s_session.closeScreen();
			s_session.openScreen(SCR_GAMEMENU);
		}
		actions = PlayerInput{};
	}
	else if (s_session.wantName)
	{
		if (pad->pressed & PSP_CTRL_LEFT)
			moveNameCursor(-1, 0);
		if (pad->pressed & PSP_CTRL_RIGHT)
			moveNameCursor(1, 0);
		if (pad->pressed & PSP_CTRL_UP)
			moveNameCursor(0, -1);
		if (pad->pressed & PSP_CTRL_DOWN)
			moveNameCursor(0, 1);
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			if (!s_nameBuffer.empty())
				s_nameBuffer.pop_back();
		}
		else if ((pad->released & PSP_CTRL_SQUARE) && s_session.wantText == Session::TEXT_SEARCH)
		{
			s_session.wantText = Session::TEXT_NONE;
			s_session.wantName = false;
		}
		else if ((pad->released & PSP_CTRL_CROSS) || (pad->pressed & PSP_CTRL_START))
		{
			if ((pad->pressed & PSP_CTRL_START) || s_nameCursor == 28)
			{
				if (s_session.wantText == Session::TEXT_SEARCH)
				{
					s_session.journalSearch = s_nameBuffer;
					const size_t first = s_session.journalSearch.find_first_not_of(' ');
					if (first == std::string::npos)
						s_session.journalSearch.clear();
					else
				{
					s_session.journalSearch.erase(0, first);
					const size_t last = s_session.journalSearch.find_last_not_of(' ');
					s_session.journalSearch.erase(last + 1);
				}
					s_journalFocus = s_journalScroll = s_journalListScroll = 0;
					s_journalTopicOpen = false;
					s_journalCurrent = -100;
					s_journalEntriesCacheKey.clear();
					s_journalLinkCacheEntry = -1;
				}
				else if (s_session.wantText == Session::TEXT_MAKENAME)
					s_session.makeName = s_nameBuffer;
				else if (s_session.wantText == Session::TEXT_CLASSNAME)
					s_session.classDraft.name = s_nameBuffer;
				else if (s_session.wantText == Session::TEXT_CLASSDESC)
					s_session.classDraft.desc = s_nameBuffer;
				else
					s_session.setName(s_nameBuffer);
				s_session.wantText = Session::TEXT_NONE;
				s_session.wantName = false;
				logf("name entry: \"%s\" committed", s_nameBuffer.c_str());
			}
			else if (s_nameCursor == 27)
			{
				if (!s_nameBuffer.empty())
					s_nameBuffer.pop_back();
			}
			else if (s_nameCursor == 26)
			{
				if (s_nameBuffer.size() < 24 && !s_nameBuffer.empty() && s_nameBuffer.back() != ' ')
					s_nameBuffer.push_back(' ');
			}
			else if (s_nameBuffer.size() < 24)
				s_nameBuffer.push_back(static_cast<char>('A' + s_nameCursor));
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_DIALOGUE && s_session.dlg.open)
	{
		const std::vector<std::string> rows = pspDialogueRows(s_session);
		const int serviceCount = pspDialogueServiceCount(s_session);
		const int lastTextScroll = std::max(0, static_cast<int>(pspDialogueTextLines(s_session).size())
			- kPspDialogueTextRows);
		if ((pad->pressed & PSP_CTRL_LTRIGGER) && s_dialogueScroll > 0)
			--s_dialogueScroll;
		if ((pad->pressed & PSP_CTRL_RTRIGGER) && s_dialogueScroll < lastTextScroll)
			++s_dialogueScroll;
		if (rows.empty())
			s_dialogueFocus = 0;
		else
			s_dialogueFocus = std::max(0, std::min(s_dialogueFocus, static_cast<int>(rows.size()) - 1));
		if (!rows.empty() && (pad->pressed & PSP_CTRL_UP))
			s_dialogueFocus = (s_dialogueFocus + static_cast<int>(rows.size()) - 1) % static_cast<int>(rows.size());
		if (!rows.empty() && (pad->pressed & PSP_CTRL_DOWN))
			s_dialogueFocus = (s_dialogueFocus + 1) % static_cast<int>(rows.size());
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			s_session.closeScreen();
			pspFreeBookArt();
		}
		else if ((pad->released & PSP_CTRL_CROSS) && !rows.empty()
			&& s_dialogueFocus >= 0 && s_dialogueFocus < static_cast<int>(rows.size()))
		{
			if (!s_session.dlg.choices.empty())
				dialogueChoose(s_session.dlg, s_session.w, s_session, s_session.dlg.choices[s_dialogueFocus].second);
			else if (s_dialogueFocus < serviceCount)
			{
				const bool hasPersuade = pspHasPersuadeService(s_session);
				const bool hasBarter = pspHasBarterService(s_session);
				const bool hasTravel = pspHasTravelService(s_session);
				const bool hasSpells = pspHasSpellService(s_session);
				const bool hasSpellmaking = pspHasSpellmakingService(s_session);
				const bool hasEnchanting = pspHasEnchantmentService(s_session);
				const bool hasTraining = pspHasTrainingService(s_session);
				const bool hasRepair = pspHasRepairService(s_session);
				const bool hasShare = pspHasShareService(s_session);
				const int shareOffset = static_cast<int>(hasPersuade) + static_cast<int>(hasBarter)
					+ static_cast<int>(hasTravel) + static_cast<int>(hasSpells) + static_cast<int>(hasSpellmaking)
					+ static_cast<int>(hasEnchanting) + static_cast<int>(hasTraining) + static_cast<int>(hasRepair);
				const bool refused = !(hasPersuade && s_dialogueFocus == 0)
					&& !(hasShare && s_dialogueFocus == shareOffset)
					&& dialogueReact(s_session.dlg, s_session.w, s_session, "Service Refusal");
				if (!refused)
				{
					const int barterOffset = static_cast<int>(hasPersuade);
					const int travelOffset = barterOffset + static_cast<int>(hasBarter);
					const int spellOffset = travelOffset + static_cast<int>(hasTravel);
					const int spellmakingOffset = spellOffset + static_cast<int>(hasSpells);
					const int enchantingOffset = spellmakingOffset + static_cast<int>(hasSpellmaking);
					const int trainingOffset = enchantingOffset + static_cast<int>(hasEnchanting);
					const int repairOffset = trainingOffset + static_cast<int>(hasTraining);
					if (hasPersuade && s_dialogueFocus == 0)
					{
						s_persuadeFocus = 0;
						s_session.screen = SCR_PERSUADE;
					}
					else if (hasBarter && s_dialogueFocus == barterOffset)
					{
						s_barterFocus = s_barterScroll = 0;
						s_session.openBarter(s_session.dlg.ref);
					}
					else if (hasTravel && s_dialogueFocus == travelOffset)
					{
						s_travelFocus = s_travelScroll = 0;
						s_session.openTravel();
					}
					else if (hasSpells && s_dialogueFocus == spellOffset)
					{
						s_spellShopFocus = 0;
						s_session.barterRef = s_session.dlg.ref;
						s_session.list2 = UiList();
						s_session.screen = SCR_SPELLS;
					}
					else if (hasSpellmaking && s_dialogueFocus == spellmakingOffset)
					{
						s_enchantFocus = s_enchantCatalogFocus = s_enchantEffectFocus = 0;
						s_enchantEditField = s_enchantPickerFocus = 0;
						s_session.makeEffects.clear();
						s_session.makeSel = -1;
						s_session.makePick = 0;
						s_session.makeName.clear();
						s_session.barterRef = s_session.dlg.ref;
						s_session.list2 = UiList();
						s_session.screen = SCR_SPELLMAKE;
					}
					else if (hasEnchanting && s_dialogueFocus == enchantingOffset)
					{
						s_enchantFocus = s_enchantCatalogFocus = s_enchantEffectFocus = 0;
						s_enchantEditField = s_enchantPickerFocus = 0;
						s_session.openEnchanting(s_session.dlg.ref);
					}
					else if (hasTraining && s_dialogueFocus == trainingOffset)
					{
						s_trainingFocus = 0;
						s_session.barterRef = s_session.dlg.ref;
						s_session.list2 = UiList();
						s_session.screen = SCR_TRAINING;
					}
					else if (hasRepair && s_dialogueFocus == repairOffset)
					{
						s_repairFocus = 0;
						s_session.openRepair(s_session.dlg.ref, -1);
					}
					else if (hasShare && s_dialogueFocus == shareOffset)
					{
						s_session.containerRef = s_session.dlg.ref;
						s_session.companionSharing = true;
						s_session.companionWarning = false;
						s_session.pickpocketing = false;
						s_session.containerPutting = false;
						s_session.grid = UiGrid();
						s_session.screen = SCR_CONTAINER;
					}
				}
				s_dialogueRevision = -1;
			}
			else
			{
				// rows holds the services first and the dialogue topics after them; the topic list itself is the
				// authoritative source for dialogueTopic (rows[s_dialogueFocus] is the same string, but using the
				// topic list keeps the service offset from being applied twice).
				const int topicIndex = s_dialogueFocus - serviceCount;
				if (topicIndex >= 0 && topicIndex < static_cast<int>(s_session.dlg.topics.size()))
					dialogueTopic(s_session.dlg, s_session.w, s_session, s_session.dlg.topics[topicIndex]);
			}
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_PERSUADE)
	{
		static const int costs[6] = { 0, 0, 0, 10, 100, 1000 };
		if (pad->pressed & PSP_CTRL_UP)
			s_persuadeFocus = (s_persuadeFocus + 5) % 6;
		if (pad->pressed & PSP_CTRL_DOWN)
			s_persuadeFocus = (s_persuadeFocus + 1) % 6;
		if (pad->released & PSP_CTRL_CIRCLE)
			s_session.screen = SCR_DIALOGUE;
		else if ((pad->released & PSP_CTRL_CROSS) && s_session.w.itemCount("gold_001") >= costs[s_persuadeFocus])
			s_session.persuade(s_persuadeFocus);
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_SPELLS)
	{
		const std::vector<std::string> spells = pspSpellsForSale(s_session);
		if (!spells.empty() && (pad->pressed & PSP_CTRL_UP))
			s_spellShopFocus = (s_spellShopFocus + static_cast<int>(spells.size()) - 1) % static_cast<int>(spells.size());
		if (!spells.empty() && (pad->pressed & PSP_CTRL_DOWN))
			s_spellShopFocus = (s_spellShopFocus + 1) % static_cast<int>(spells.size());
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			s_session.barterRef = -1;
			s_session.screen = SCR_DIALOGUE;
		}
		else if ((pad->released & PSP_CTRL_CROSS) && !spells.empty() && s_spellShopFocus < static_cast<int>(spells.size()))
			s_session.buySpell(s_session.barterRef, spells[s_spellShopFocus]);
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_BARTER)
	{
		std::vector<PspBarterItem> items = pspBarterItems(s_session);
		if (s_session.barterCounting)
		{
			const int minimum = s_barterFocus >= 0 && s_barterFocus < static_cast<int>(items.size())
				&& items[s_barterFocus].dealt > 0 ? 0 : 1;
			if (pad->pressed & PSP_CTRL_LEFT) --s_session.barterCount;
			if (pad->pressed & PSP_CTRL_RIGHT) ++s_session.barterCount;
			if (pad->pressed & PSP_CTRL_LTRIGGER) s_session.barterCount -= 10;
			if (pad->pressed & PSP_CTRL_RTRIGGER) s_session.barterCount += 10;
			const int maximum = s_barterFocus >= 0 && s_barterFocus < static_cast<int>(items.size())
				? items[s_barterFocus].count : 0;
			s_session.barterCount = std::max(minimum, std::min(s_session.barterCount, maximum));
			if (pad->released & PSP_CTRL_CIRCLE)
				s_session.barterCounting = false;
			else if ((pad->released & PSP_CTRL_CROSS) && s_barterFocus >= 0 && s_barterFocus < static_cast<int>(items.size()))
			{
				const PspBarterItem& item = items[s_barterFocus];
				bool found = false;
				for (size_t i = 0; i < s_session.barterDeal.size(); ++i)
				{
					Session::BarterLine& line = s_session.barterDeal[i];
					if (line.sell == s_session.barterSell && line.from == item.from && line.index == item.index)
					{
						found = true;
						if (s_session.barterCount > 0)
							line.count = s_session.barterCount;
						else
							s_session.barterDeal.erase(s_session.barterDeal.begin() + i);
						break;
					}
				}
				if (!found && s_session.barterCount > 0)
					s_session.barterDeal.push_back({ s_session.barterSell, item.from, item.index, s_session.barterCount });
				s_session.haggleOffer = -1;
				s_session.barterCounting = false;
			}
		}
		else
		{
			if (pad->pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER))
			{
				s_session.barterSell = !s_session.barterSell;
				s_barterFocus = s_barterScroll = 0;
				items = pspBarterItems(s_session);
			}
			if (!items.empty() && (pad->pressed & PSP_CTRL_UP))
				s_barterFocus = (s_barterFocus + static_cast<int>(items.size()) - 1) % static_cast<int>(items.size());
			if (!items.empty() && (pad->pressed & PSP_CTRL_DOWN))
				s_barterFocus = (s_barterFocus + 1) % static_cast<int>(items.size());
			if (s_barterFocus < s_barterScroll) s_barterScroll = s_barterFocus;
			if (s_barterFocus >= s_barterScroll + 8) s_barterScroll = s_barterFocus - 7;
			const int balance = s_session.barterBalance();
			const int price0 = std::abs(balance);
			int offer = s_session.barterHaggled(price0);
			if (!s_session.barterDeal.empty() && (pad->pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)))
			{
				const int direction = (pad->pressed & PSP_CTRL_RIGHT) ? 1 : -1;
				const float stepSize = std::max(1.0f, price0 * 0.05f);
				const int stepIndex = static_cast<int>(std::round((offer - price0) / stepSize)) + direction;
				s_session.haggleOffer = std::max(0, price0 + static_cast<int>(std::round(stepSize * stepIndex)));
			}
			if ((pad->released & PSP_CTRL_CROSS) && !items.empty() && s_barterFocus < static_cast<int>(items.size()))
			{
				const PspBarterItem& item = items[s_barterFocus];
				if (item.count > 1)
				{
					s_session.barterCounting = true;
					s_session.barterCount = item.dealt > 0 ? item.dealt : 1;
				}
				else
				{
					auto found = std::find_if(s_session.barterDeal.begin(), s_session.barterDeal.end(), [&](const Session::BarterLine& line) {
						return line.sell == s_session.barterSell && line.from == item.from && line.index == item.index;
					});
					if (found == s_session.barterDeal.end())
						s_session.barterDeal.push_back({ s_session.barterSell, item.from, item.index, 1 });
					else
						s_session.barterDeal.erase(found);
					s_session.haggleOffer = -1;
				}
			}
			if (pad->released & PSP_CTRL_SQUARE)
			{
				s_session.barterDeal.clear();
				s_session.haggleOffer = -1;
			}
			if (pad->released & PSP_CTRL_TRIANGLE)
			{
				if (s_session.barterDeal.empty())
					s_session.notify(s_session.w.game.gmst("sbarterdialog11", "You need to trade items before making an offer."));
				else
					s_session.barterOffer();
			}
			if ((pad->released & PSP_CTRL_CIRCLE) && s_session.screen == SCR_BARTER)
			{
				s_session.barterRef = -1;
				s_session.barterDeal.clear();
				s_session.barterCounting = false;
				s_session.screen = SCR_DIALOGUE;
				s_session.playSound(-1, "Menu Click");
			}
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_TRAINING)
	{
		int best[3];
		s_session.trainerSkills(best);
		if (pad->pressed & PSP_CTRL_UP)
			s_trainingFocus = (s_trainingFocus + 2) % 3;
		if (pad->pressed & PSP_CTRL_DOWN)
			s_trainingFocus = (s_trainingFocus + 1) % 3;
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			s_session.barterRef = -1;
			s_session.screen = SCR_DIALOGUE;
		}
		else if ((pad->released & PSP_CTRL_CROSS) && best[s_trainingFocus] >= 0)
			s_session.trainSkill(best[s_trainingFocus]);
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_SPELLMAKE)
	{
		if (s_session.makePick)
		{
			const int count = s_session.makePick == 1 ? 27 : 8;
			if (pad->pressed & PSP_CTRL_UP)
				s_enchantPickerFocus = (s_enchantPickerFocus + count - 1) % count;
			if (pad->pressed & PSP_CTRL_DOWN)
				s_enchantPickerFocus = (s_enchantPickerFocus + 1) % count;
			if (pad->released & PSP_CTRL_CROSS)
			{
				if (s_session.makeSel >= 0 && s_session.makeSel < static_cast<int>(s_session.makeEffects.size()))
				{
					if (s_session.makePick == 1)
						s_session.makeEffects[s_session.makeSel].skill = s_enchantPickerFocus;
					else
						s_session.makeEffects[s_session.makeSel].attribute = s_enchantPickerFocus;
				}
				s_session.makePick = 0;
			}
			if (pad->released & PSP_CTRL_CIRCLE)
			{
				if (s_session.makeSel >= 0 && s_session.makeSel < static_cast<int>(s_session.makeEffects.size()))
					s_session.makeEffects.erase(s_session.makeEffects.begin() + s_session.makeSel);
				s_session.makeSel = s_session.makeEffects.empty() ? -1 : static_cast<int>(s_session.makeEffects.size()) - 1;
				s_session.makePick = 0;
			}
		}
		else
		{
			if (pad->released & PSP_CTRL_CIRCLE)
			{
				s_session.makeEffects.clear();
				s_session.makeSel = -1;
				s_session.makePick = 0;
				s_session.barterRef = -1;
				s_session.screen = SCR_DIALOGUE;
			}
			if (pad->pressed & PSP_CTRL_UP)
				s_enchantFocus = (s_enchantFocus + 3) % 4;
			if (pad->pressed & PSP_CTRL_DOWN)
				s_enchantFocus = (s_enchantFocus + 1) % 4;
			const int direction = (pad->pressed & PSP_CTRL_RIGHT) ? 1 : (pad->pressed & PSP_CTRL_LEFT) ? -1 : 0;
			if (direction && s_enchantFocus == 0)
			{
				const std::vector<SpellEffect> known = pspUsableEnchantEffects(s_session, 7);
				if (!known.empty())
					s_enchantCatalogFocus = (s_enchantCatalogFocus + direction + static_cast<int>(known.size()))
						% static_cast<int>(known.size());
			}
			if (s_enchantFocus == 1 && !s_session.makeEffects.empty()
				&& (pad->pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)))
			{
				const int step = (pad->pressed & PSP_CTRL_RTRIGGER) ? 1 : -1;
				s_enchantEffectFocus = (s_enchantEffectFocus + step + static_cast<int>(s_session.makeEffects.size()))
					% static_cast<int>(s_session.makeEffects.size());
				s_session.makeSel = s_enchantEffectFocus;
			}
			if (s_enchantFocus == 1 && (pad->released & PSP_CTRL_SQUARE))
				s_enchantEditField = (s_enchantEditField + 1) % 5;
			if (s_enchantFocus == 1 && (pad->released & PSP_CTRL_TRIANGLE) && !s_session.makeEffects.empty())
			{
				s_session.makeEffects.erase(s_session.makeEffects.begin() + s_enchantEffectFocus);
				s_enchantEffectFocus = s_session.makeEffects.empty() ? 0
					: std::min(s_enchantEffectFocus, static_cast<int>(s_session.makeEffects.size()) - 1);
				s_session.makeSel = s_enchantEffectFocus;
			}
			if (s_enchantFocus == 1 && direction && !s_session.makeEffects.empty())
			{
				SpellEffect& effect = s_session.makeEffects[s_enchantEffectFocus];
				if (s_enchantEditField == 0)
				{
					const int flags = s_session.effectFlags(effect.effect);
					for (int step = 1; step <= 3; ++step)
					{
						const int range = (effect.range + direction * step + 6) % 3;
						const int flag = range == 0 ? 0x40 : range == 1 ? 0x80 : 0x100;
						if ((flags & flag) && (7 & (1 << range))) { effect.range = range; break; }
					}
				}
				else if (s_enchantEditField == 1 && !(s_session.effectFlags(effect.effect) & 0x8))
					effect.min = std::max(1, std::min(effect.max, effect.min + direction));
				else if (s_enchantEditField == 2 && !(s_session.effectFlags(effect.effect) & 0x8))
					effect.max = std::max(effect.min, std::min(100, effect.max + direction));
				else if (s_enchantEditField == 3 && !(s_session.effectFlags(effect.effect) & 0x4))
					effect.duration = std::max(1, std::min(300, effect.duration + direction));
				else if (s_enchantEditField == 4)
					effect.area = std::max(0, std::min(100, effect.area + direction));
			}
			if ((pad->released & PSP_CTRL_CROSS) && s_enchantFocus == 0 && s_session.makeEffects.size() < 8)
			{
				const std::vector<SpellEffect> known = pspUsableEnchantEffects(s_session, 7);
				if (s_enchantCatalogFocus < static_cast<int>(known.size()))
				{
					s_session.makeEffects.push_back(s_session.newEffect(known[s_enchantCatalogFocus], 7));
					s_enchantEffectFocus = s_session.makeSel = static_cast<int>(s_session.makeEffects.size()) - 1;
					s_session.askEffectTarget();
					s_enchantPickerFocus = 0;
				}
			}
			if ((pad->released & PSP_CTRL_CROSS) && s_enchantFocus == 2)
			{
				s_nameBuffer = s_session.makeName;
				s_nameCursor = 0;
				s_session.wantText = Session::TEXT_MAKENAME;
				s_session.wantName = true;
			}
			if ((pad->released & PSP_CTRL_CROSS) && s_enchantFocus == 3)
				s_session.spellmakeConfirm();
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_ENCHANT)
	{
		if (s_session.makePick)
		{
			const int count = s_session.makePick == 1 ? 27 : 8;
			if (pad->pressed & PSP_CTRL_UP)
				s_enchantPickerFocus = (s_enchantPickerFocus + count - 1) % count;
			if (pad->pressed & PSP_CTRL_DOWN)
				s_enchantPickerFocus = (s_enchantPickerFocus + 1) % count;
			if (pad->released & PSP_CTRL_CROSS)
			{
				if (s_session.makeSel >= 0 && s_session.makeSel < static_cast<int>(s_session.makeEffects.size()))
				{
					if (s_session.makePick == 1)
						s_session.makeEffects[s_session.makeSel].skill = s_enchantPickerFocus;
					else
						s_session.makeEffects[s_session.makeSel].attribute = s_enchantPickerFocus;
				}
				s_session.makePick = 0;
			}
			if (pad->released & PSP_CTRL_CIRCLE)
			{
				if (s_session.makeSel >= 0 && s_session.makeSel < static_cast<int>(s_session.makeEffects.size()))
					s_session.makeEffects.erase(s_session.makeEffects.begin() + s_session.makeSel);
				s_session.makeSel = s_session.makeEffects.empty() ? -1 : static_cast<int>(s_session.makeEffects.size()) - 1;
				s_session.makePick = 0;
			}
		}
		else
		{
			if (pad->released & PSP_CTRL_CIRCLE)
			{
				s_session.makeEffects.clear();
				s_session.makeSel = -1;
				s_session.makePick = 0;
				s_session.enchanterRef = -1;
				s_session.screen = s_session.dlg.open ? SCR_DIALOGUE : SCR_INVENTORY;
			}
			if (pad->pressed & PSP_CTRL_UP)
				s_enchantFocus = (s_enchantFocus + 6) % 7;
			if (pad->pressed & PSP_CTRL_DOWN)
				s_enchantFocus = (s_enchantFocus + 1) % 7;
			const int direction = (pad->pressed & PSP_CTRL_RIGHT) ? 1 : (pad->pressed & PSP_CTRL_LEFT) ? -1 : 0;
			if (direction && (s_enchantFocus == 0 || s_enchantFocus == 1))
			{
				std::vector<int> items, gems;
				s_session.enchantChoices(items, gems);
				const std::vector<int>& choices = s_enchantFocus == 0 ? items : gems;
				int& selected = s_enchantFocus == 0 ? s_session.enchantItem : s_session.enchantGem;
				if (!choices.empty())
				{
					auto found = std::find(choices.begin(), choices.end(), selected);
					int at = found == choices.end() ? 0 : static_cast<int>(found - choices.begin());
					selected = choices[(at + direction + static_cast<int>(choices.size())) % static_cast<int>(choices.size())];
					if (s_enchantFocus == 0)
						s_session.syncEnchantName();
				}
			}
			else if (direction && s_enchantFocus == 2)
			{
				const Object* item = s_session.enchantItem >= 0
					? s_session.w.game.object(s_session.w.inventory[s_session.enchantItem].id) : nullptr;
				const int types = castTypesFor(item);
				for (int step = 1; step <= 4; ++step)
				{
					const int type = (s_session.enchantType + direction * step + 8) % 4;
					if (types & (1 << type))
					{
						s_session.enchantType = type;
						const int ranges = pspEnchantRanges(type);
						for (SpellEffect& effect : s_session.makeEffects)
						{
						if (type == 3) effect.range = 0;
						else if (type == 1 && effect.range == 0) effect.range = 1;
						if (!(ranges & (1 << effect.range))) effect.range = (ranges & 2) ? 1 : (ranges & 4) ? 2 : 0;
					}
						break;
					}
				}
			}
			else if (direction && s_enchantFocus == 3)
			{
				const std::vector<SpellEffect> known = pspUsableEnchantEffects(s_session, pspEnchantRanges(s_session.enchantType));
				if (!known.empty())
					s_enchantCatalogFocus = (s_enchantCatalogFocus + direction + static_cast<int>(known.size())) % static_cast<int>(known.size());
			}
			if (s_enchantFocus == 4 && !s_session.makeEffects.empty()
				&& (pad->pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)))
			{
				const int step = (pad->pressed & PSP_CTRL_RTRIGGER) ? 1 : -1;
				s_enchantEffectFocus = (s_enchantEffectFocus + step + static_cast<int>(s_session.makeEffects.size()))
					% static_cast<int>(s_session.makeEffects.size());
				s_session.makeSel = s_enchantEffectFocus;
			}
			if (s_enchantFocus == 4 && (pad->released & PSP_CTRL_SQUARE))
				s_enchantEditField = (s_enchantEditField + 1) % 5;
			if (s_enchantFocus == 4 && (pad->released & PSP_CTRL_TRIANGLE) && !s_session.makeEffects.empty())
			{
				s_session.makeEffects.erase(s_session.makeEffects.begin() + s_enchantEffectFocus);
				s_enchantEffectFocus = s_session.makeEffects.empty() ? 0
					: std::min(s_enchantEffectFocus, static_cast<int>(s_session.makeEffects.size()) - 1);
				s_session.makeSel = s_enchantEffectFocus;
			}
			if (s_enchantFocus == 4 && direction && !s_session.makeEffects.empty()
				&& !(pad->pressed & PSP_CTRL_UP) && !(pad->pressed & PSP_CTRL_DOWN))
			{
				SpellEffect& effect = s_session.makeEffects[s_enchantEffectFocus];
				const int type = s_session.enchantType;
				const int ranges = pspEnchantRanges(type);
				if (s_enchantEditField == 0)
				{
					const int flags = s_session.effectFlags(effect.effect);
					for (int step = 1; step <= 3; ++step)
					{
						const int range = (effect.range + direction * step + 6) % 3;
						const int flag = range == 0 ? 0x40 : range == 1 ? 0x80 : 0x100;
						if ((flags & flag) && (ranges & (1 << range))) { effect.range = range; break; }
					}
				}
				else if (s_enchantEditField == 1 && !(s_session.effectFlags(effect.effect) & 0x8))
					effect.min = std::max(1, std::min(effect.max, effect.min + direction));
				else if (s_enchantEditField == 2 && !(s_session.effectFlags(effect.effect) & 0x8))
					effect.max = std::max(effect.min, std::min(100, effect.max + direction));
				else if (s_enchantEditField == 3 && !(s_session.effectFlags(effect.effect) & 0x4) && type != 3)
					effect.duration = std::max(1, std::min(300, effect.duration + direction));
				else if (s_enchantEditField == 4)
					effect.area = std::max(0, std::min(100, effect.area + direction));
			}
			if ((pad->released & PSP_CTRL_CROSS) && s_enchantFocus == 3 && s_session.makeEffects.size() < 4)
			{
				const std::vector<SpellEffect> known = pspUsableEnchantEffects(s_session, pspEnchantRanges(s_session.enchantType));
				if (s_enchantCatalogFocus < static_cast<int>(known.size()))
				{
					s_session.makeEffects.push_back(known[s_enchantCatalogFocus]);
					s_enchantEffectFocus = s_session.makeSel = static_cast<int>(s_session.makeEffects.size()) - 1;
					s_session.askEffectTarget();
					s_enchantPickerFocus = 0;
				}
			}
			if ((pad->released & PSP_CTRL_CROSS) && s_enchantFocus == 5)
			{
				s_nameBuffer = s_session.makeName;
				s_nameCursor = 0;
				s_session.wantText = Session::TEXT_MAKENAME;
				s_session.wantName = true;
			}
			if ((pad->released & PSP_CTRL_CROSS) && s_enchantFocus == 6)
				s_session.enchantConfirm();
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_REPAIR)
	{
		std::vector<int> items;
		for (size_t i = 0; i < s_session.w.inventory.size(); ++i)
		{
			const InventoryItem& item = s_session.w.inventory[i];
			const Object* object = s_session.w.game.object(item.id);
			if (object && object->health > 0 && (object->recType == REC_WEAP || object->recType == REC_ARMO)
				&& s_session.itemCondition(item) < object->health)
				items.push_back(static_cast<int>(i));
		}
		if (items.empty())
			s_repairFocus = 0;
		else
		{
			s_repairFocus = std::max(0, std::min(s_repairFocus, static_cast<int>(items.size()) - 1));
			if (pad->pressed & PSP_CTRL_UP)
				s_repairFocus = (s_repairFocus + static_cast<int>(items.size()) - 1) % static_cast<int>(items.size());
			if (pad->pressed & PSP_CTRL_DOWN)
				s_repairFocus = (s_repairFocus + 1) % static_cast<int>(items.size());
			if ((pad->released & PSP_CTRL_CROSS) && s_session.repairRef < 0
				&& (s_session.repairTool < 0 || s_session.repairTool >= static_cast<int>(s_session.w.inventory.size())))
			{
				s_session.notify("Your repair tool is used up.");
				s_session.repairTool = -1;
				s_session.screen = SCR_INVENTORY;
			}
			else if (pad->released & PSP_CTRL_CROSS)
				s_session.repairOne(items[s_repairFocus]);
		}
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			if (s_session.repairRef >= 0)
			{
				s_session.repairRef = -1;
				s_session.screen = SCR_DIALOGUE;
			}
			else
			{
				s_session.repairTool = -1;
				s_session.screen = SCR_INVENTORY;
			}
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_TRAVEL)
	{
		const int ref = s_session.barterRef;
		const int actor = ref >= 0 && ref < static_cast<int>(s_session.w.refs.size()) ? s_session.w.refs[ref].actor : -1;
		const int count = actor >= 0 && actor < static_cast<int>(s_session.w.game.actors.size())
			? static_cast<int>(s_session.w.game.actors[actor].travel.size()) : 0;
		if (count > 0 && (pad->pressed & PSP_CTRL_UP))
			s_travelFocus = (s_travelFocus + count - 1) % count;
		if (count > 0 && (pad->pressed & PSP_CTRL_DOWN))
			s_travelFocus = (s_travelFocus + 1) % count;
		if (count > 0)
		{
			if (s_travelFocus < s_travelScroll) s_travelScroll = s_travelFocus;
			if (s_travelFocus >= s_travelScroll + 6) s_travelScroll = s_travelFocus - 5;
		}
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			s_session.barterRef = -1;
			s_session.screen = SCR_DIALOGUE;
		}
		else if ((pad->released & PSP_CTRL_CROSS) && count > 0)
			s_session.travelGo(s_travelFocus);
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_REST)
	{
		if (s_session.restDone >= 0)
			s_session.restUpdate((pad->released & PSP_CTRL_CIRCLE) != 0);
		else
		{
			const int count = s_session.restSleep ? 3 : 2;
			if (pad->pressed & PSP_CTRL_UP)
				s_restFocus = (s_restFocus + count - 1) % count;
			if (pad->pressed & PSP_CTRL_DOWN)
				s_restFocus = (s_restFocus + 1) % count;
			if (pad->pressed & PSP_CTRL_LEFT)
				s_session.restHours = std::max(1, s_session.restHours - 1);
			if (pad->pressed & PSP_CTRL_RIGHT)
				s_session.restHours = std::min(24, s_session.restHours + 1);
			if (pad->released & PSP_CTRL_CIRCLE)
				s_session.closeScreen();
			else if (pad->released & PSP_CTRL_CROSS)
			{
				if (s_session.restSleep && s_restFocus == 2)
					s_session.closeScreen();
				else if (!s_session.restSleep && s_restFocus == 1)
					s_session.closeScreen();
				else
					s_session.startRest(s_session.restSleep && s_restFocus == 0 ? s_session.hoursToHeal() : s_session.restHours);
			}
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_LEVELUP)
	{
		if (pad->pressed & PSP_CTRL_DOWN)
			s_session.levelCursor = s_session.levelCursor == 8 || s_session.levelCursor % 4 == 3 ? 8 : s_session.levelCursor + 1;
		if (pad->pressed & PSP_CTRL_UP)
			s_session.levelCursor = s_session.levelCursor == 8 ? 3 : s_session.levelCursor % 4 == 0 ? s_session.levelCursor : s_session.levelCursor - 1;
		if ((pad->pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) && s_session.levelCursor < 8)
			s_session.levelCursor = (s_session.levelCursor + 4) % 8;
		if ((pad->released & PSP_CTRL_CROSS) && s_session.levelCursor < 8
			&& s_session.w.stats.attributes[s_session.levelCursor] < 100)
		{
			auto it = std::find(s_session.levelPicks.begin(), s_session.levelPicks.end(), s_session.levelCursor);
			if (it != s_session.levelPicks.end())
				s_session.levelPicks.erase(it);
			else
			{
				int available = 0;
				for (int value : s_session.w.stats.attributes)
					available += value < 100;
				const size_t need = static_cast<size_t>(std::min(3, available));
				if (s_session.levelPicks.size() < need)
					s_session.levelPicks.push_back(s_session.levelCursor);
				else if (!s_session.levelPicks.empty())
					s_session.levelPicks.back() = s_session.levelCursor;
			}
		}
		if ((pad->released & PSP_CTRL_CROSS) && s_session.levelCursor == 8)
		{
			int available = 0;
			for (int value : s_session.w.stats.attributes)
				available += value < 100;
			if (s_session.levelPicks.size() == static_cast<size_t>(std::min(3, available)))
			{
				s_session.applyLevelUp();
				s_session.closeScreen();
			}
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_CONTAINER)
	{
		if (s_session.containerRef < 0 || s_session.containerRef >= static_cast<int>(s_session.w.refs.size()))
			s_session.closeScreen();
		else
		{
			Ref& container = s_session.w.refs[s_session.containerRef];
			if (s_containerRef != s_session.containerRef)
			{
				s_containerRef = s_session.containerRef;
				s_containerFocus = s_containerScroll = 0;
			}
			const bool canPut = !s_session.pickpocketing;
			if (s_session.companionWarning)
			{
				if (pad->released & PSP_CTRL_CROSS)
				{
					s_session.companionWarning = s_session.companionSharing = false;
					s_session.screen = SCR_DIALOGUE;
					s_session.closeScreen();
				}
				else if (pad->released & PSP_CTRL_CIRCLE)
					s_session.companionWarning = false;
			}
			else
			{
				if (canPut && (pad->pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)))
				{
					s_session.containerPutting = !s_session.containerPutting;
					s_containerFocus = s_containerScroll = 0;
					s_session.playSound(-1, "Menu Click");
				}
				const bool putting = s_session.containerPutting && canPut;
				const std::vector<int> rows = putting ? pspInventoryRows(s_session) : std::vector<int>();
				const int count = putting ? static_cast<int>(rows.size()) : static_cast<int>(container.contents.size());
				if (count > 0 && (pad->pressed & PSP_CTRL_UP))
					s_containerFocus = (s_containerFocus + count - 1) % count;
				if (count > 0 && (pad->pressed & PSP_CTRL_DOWN))
					s_containerFocus = (s_containerFocus + 1) % count;
				if (count > 0 && s_containerFocus < s_containerScroll)
					s_containerScroll = s_containerFocus;
				if (s_containerFocus >= s_containerScroll + 9)
					s_containerScroll = s_containerFocus - 8;
				if ((pad->released & PSP_CTRL_CROSS) && count > 0 && s_containerFocus < count)
				{
					if (putting)
					{
						if (s_session.containerPut(rows[s_containerFocus]))
							s_containerFocus = std::min(s_containerFocus, std::max(0, count - 2));
					}
					else
					{
						const int index = s_containerFocus;
						bool taken = false;
						if (s_session.pickpocketing)
						{
							const ContentItem& item = container.contents[index];
							const Object* object = s_session.w.game.object(item.second);
							const float value = object ? static_cast<float>(object->value * stockCount(item.first)) : 0.0f;
							if (s_session.pickpocketCaught(10.0f * s_session.w.game.gmstf("fpickpocketmod", 0.3f) * value))
							{
								logf("pickpocket: caught taking %s from %s", item.second.c_str(), container.id.c_str());
								s_session.say(s_session.containerRef, "", s_session.w.game.gmst("scaughtstealingmessage", "Hey he's stealing my stuff!"));
								s_session.crimeSeen(Session::CRIME_PICKPOCKET, 0, s_session.containerRef);
								s_session.reportCrime(s_session.containerRef, static_cast<int>(s_session.w.game.gmstf("icrimepickpocket", 25)));
								s_session.pickpocketing = false;
								s_session.closeScreen();
								taken = true;
							}
							else
							{
								s_session.w.markStolen(item.second, stockCount(item.first), container.idLower);
								s_session.useSkill(19, 1);
								logf("pickpocket: took %s x%d from %s", item.second.c_str(), stockCount(item.first), container.id.c_str());
								s_session.containerTake(index, false);
								taken = true;
							}
						}
						if (!taken && s_session.screen == SCR_CONTAINER)
							s_session.containerTake(index, true);
						if (s_session.screen == SCR_CONTAINER)
							s_containerFocus = std::min(s_containerFocus, std::max(0, count - 2));
				}
				}
				if (!putting && (pad->released & PSP_CTRL_SQUARE))
				{
					while (!container.contents.empty() && s_session.screen == SCR_CONTAINER)
					{
						if (s_session.pickpocketing)
						{
						const ContentItem item = container.contents.front();
						const Object* object = s_session.w.game.object(item.second);
						const float value = object ? static_cast<float>(object->value * stockCount(item.first)) : 0.0f;
						if (s_session.pickpocketCaught(10.0f * s_session.w.game.gmstf("fpickpocketmod", 0.3f) * value))
						{
							logf("pickpocket: caught taking %s from %s", item.second.c_str(), container.id.c_str());
							s_session.say(s_session.containerRef, "", s_session.w.game.gmst("scaughtstealingmessage", "Hey he's stealing my stuff!"));
							s_session.crimeSeen(Session::CRIME_PICKPOCKET, 0, s_session.containerRef);
							s_session.reportCrime(s_session.containerRef, static_cast<int>(s_session.w.game.gmstf("icrimepickpocket", 25)));
							s_session.pickpocketing = false;
							s_session.closeScreen();
							break;
						}
						s_session.w.markStolen(item.second, stockCount(item.first), container.idLower);
						s_session.useSkill(19, 1);
					}
					s_session.containerTake(0, !s_session.pickpocketing);
				}
			}
			if ((pad->released & PSP_CTRL_TRIANGLE) && (container.recType == REC_NPC_ || container.recType == REC_CREA) && container.dead)
			{
				if (container.obj && !container.obj->script.empty())
					s_session.notify(s_session.w.game.gmst("sdisposecorpsefail", "You can not remove this corpse"));
				else
				{
					s_session.w.setEnabled(s_session.containerRef, false);
					s_session.closeScreen();
				}
			}
			if ((pad->released & PSP_CTRL_CIRCLE) && s_session.screen == SCR_CONTAINER)
			{
				if (s_session.companionSharing)
					s_session.companionShareClose();
				else
				{
					if (container.recType == REC_CONT && (!container.obj || !container.obj->organic))
						s_session.playSound(-1, "chest close");
					s_session.closeScreen();
				}
			}
			}
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_INVENTORY)
	{
		std::vector<int> rows = pspInventoryRows(s_session);
		if (s_session.dropCounting && s_inventoryFocus >= 0 && s_inventoryFocus < static_cast<int>(rows.size()))
		{
			const int index = rows[s_inventoryFocus];
			const int have = s_session.w.inventory[index].count;
			int change = 0;
			if (pad->pressed & PSP_CTRL_LEFT) --change;
			if (pad->pressed & PSP_CTRL_RIGHT) ++change;
			if (pad->pressed & PSP_CTRL_DOWN) change -= 10;
			if (pad->pressed & PSP_CTRL_UP) change += 10;
			s_session.dropCount = std::max(1, std::min(have, s_session.dropCount + change));
			if (pad->released & PSP_CTRL_CIRCLE)
				s_session.dropCounting = false;
			else if (pad->released & PSP_CTRL_CROSS)
			{
				s_session.dropFromInventory(index, s_session.dropCount);
				s_session.dropCounting = false;
			}
		}
		else
		{
			bool quickAssigned = false;
			static const unsigned quickButtons[4] = { PSP_CTRL_UP, PSP_CTRL_RIGHT, PSP_CTRL_DOWN, PSP_CTRL_LEFT };
			if ((pad->held & PSP_CTRL_SELECT) && !rows.empty()
				&& s_inventoryFocus >= 0 && s_inventoryFocus < static_cast<int>(rows.size()))
			{
				for (int slot = 0; slot < 4; ++slot)
					if (pad->pressed & quickButtons[slot])
					{
						const InventoryItem& item = s_session.w.inventory[rows[s_inventoryFocus]];
						const Object* object = s_session.w.game.object(item.id);
						static const char* const directions[4] = { "UP", "RIGHT", "DOWN", "LEFT" };
						s_session.w.stats.quickKeys[slot] = "inv:" + item.id;
						s_session.notify(std::string("Quick key ") + directions[slot] + ": "
							+ (object ? object->name.str() : item.id));
						s_session.playSound(-1, "Menu Click");
						quickAssigned = true;
						break;
					}
			}
			if (!quickAssigned && (pad->pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)))
			{
				const int direction = (pad->pressed & PSP_CTRL_RTRIGGER) ? 1 : -1;
				s_session.invTab = (s_session.invTab + direction + 5) % 5;
				s_inventoryFocus = 0;
				rows = pspInventoryRows(s_session);
			}
			if (!quickAssigned && !rows.empty())
			{
				const int cols = 8, count = static_cast<int>(rows.size());
				if (pad->pressed & PSP_CTRL_UP)
					s_inventoryFocus = s_inventoryFocus >= cols ? s_inventoryFocus - cols : s_inventoryFocus;
				else if (pad->pressed & PSP_CTRL_DOWN)
					s_inventoryFocus = std::min(count - 1, s_inventoryFocus + cols);
				else if (pad->pressed & PSP_CTRL_LEFT)
					s_inventoryFocus = std::max(0, s_inventoryFocus - 1);
				else if (pad->pressed & PSP_CTRL_RIGHT)
					s_inventoryFocus = std::min(count - 1, s_inventoryFocus + 1);
			}
			if (!quickAssigned && (pad->released & PSP_CTRL_CIRCLE))
			{
				const bool back = s_hubBack;
				s_hubBack = false;
				s_session.closeScreen();
				if (back)
				{
					s_session.openScreen(SCR_GAMEMENU);
					pspLoadMenuTexture();
				}
			}
			else if (!quickAssigned && (pad->released & PSP_CTRL_CROSS) && !rows.empty())
				acceptPspInventoryChoice(s_session, false);
			else if (!quickAssigned && (pad->released & PSP_CTRL_TRIANGLE) && !rows.empty())
			{
				if (pad->held & PSP_CTRL_SELECT)
					acceptPspInventoryChoice(s_session, false, false, true);
				else
					acceptPspInventoryChoice(s_session, false, true);
			}
			else if (!quickAssigned && (pad->released & PSP_CTRL_SQUARE) && !rows.empty())
				acceptPspInventoryChoice(s_session, true);
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_ALCHEMY)
	{
		const std::vector<std::string> ingredients = pspAlchemyIngredients(s_session);
		const int count = s_alchemyPane == 0 ? static_cast<int>(ingredients.size()) : static_cast<int>(s_session.alchemySlots.size());
		s_alchemyFocus = count > 0 ? std::max(0, std::min(s_alchemyFocus, count - 1)) : 0;
		if (pad->pressed & PSP_CTRL_LEFT)
		{
			s_alchemyPane = 0;
			s_alchemyFocus = ingredients.empty() ? 0 : std::min(s_alchemyFocus, static_cast<int>(ingredients.size()) - 1);
		}
		if (pad->pressed & PSP_CTRL_RIGHT)
		{
			s_alchemyPane = 1;
			s_alchemyFocus = s_session.alchemySlots.empty() ? 0 : std::min(s_alchemyFocus, static_cast<int>(s_session.alchemySlots.size()) - 1);
		}
		const int paneCount = s_alchemyPane == 0 ? static_cast<int>(ingredients.size()) : static_cast<int>(s_session.alchemySlots.size());
		if (paneCount > 0 && (pad->pressed & PSP_CTRL_UP))
			s_alchemyFocus = (s_alchemyFocus + paneCount - 1) % paneCount;
		if (paneCount > 0 && (pad->pressed & PSP_CTRL_DOWN))
			s_alchemyFocus = (s_alchemyFocus + 1) % paneCount;
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			s_session.alchemySlots.clear();
			s_session.screen = SCR_INVENTORY;
		}
		else if (pad->released & PSP_CTRL_CROSS)
		{
			if (s_alchemyPane == 0 && s_alchemyFocus < static_cast<int>(ingredients.size()))
			{
				const std::string& id = ingredients[s_alchemyFocus];
				if (s_session.alchemySlots.size() < 4
					&& std::find(s_session.alchemySlots.begin(), s_session.alchemySlots.end(), id) == s_session.alchemySlots.end())
				{
					s_session.alchemySlots.push_back(id);
					s_session.playSound(-1, "Item Ingredient Up");
				}
			}
			else if (s_alchemyPane == 1 && s_alchemyFocus < static_cast<int>(s_session.alchemySlots.size()))
			{
				s_session.alchemySlots.erase(s_session.alchemySlots.begin() + s_alchemyFocus);
				s_alchemyFocus = std::min(s_alchemyFocus, std::max(0, static_cast<int>(s_session.alchemySlots.size()) - 1));
				s_session.playSound(-1, "Menu Click");
			}
		}
		else if (pad->released & PSP_CTRL_TRIANGLE)
		{
			if (s_session.alchemySlots.size() >= 2)
				s_session.brewPotion();
			else
				s_session.notify("Choose at least two ingredients.");
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_RECHARGE)
	{
		int gem = -1;
		for (size_t i = 0; i < s_session.w.inventory.size(); ++i)
			if (s_session.w.inventory[i].soul == s_session.rechargeGem)
				gem = static_cast<int>(i);
		const std::vector<int> items = pspRechargeItems(s_session);
		if (items.empty())
			s_rechargeFocus = 0;
		else
		{
			s_rechargeFocus = std::max(0, std::min(s_rechargeFocus, static_cast<int>(items.size()) - 1));
			if (pad->pressed & PSP_CTRL_UP)
				s_rechargeFocus = (s_rechargeFocus + static_cast<int>(items.size()) - 1) % static_cast<int>(items.size());
			if (pad->pressed & PSP_CTRL_DOWN)
				s_rechargeFocus = (s_rechargeFocus + 1) % static_cast<int>(items.size());
		}
		if ((pad->released & PSP_CTRL_CIRCLE) || gem < 0)
		{
			s_session.rechargeGem.clear();
			s_session.screen = SCR_INVENTORY;
		}
		else if ((pad->released & PSP_CTRL_CROSS) && !items.empty())
		{
			s_session.rechargeItem(items[s_rechargeFocus], gem);
			s_session.rechargeGem.clear();
			s_session.screen = SCR_INVENTORY;
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_BOOK)
	{
		s_bookPressedButton = -1;
		const int pageCount = pspBookSpreadCount(s_session);
		if (pad->pressed & (PSP_CTRL_LEFT | PSP_CTRL_LTRIGGER))
		{
			s_bookPressedButton = 0;
			if (s_session.bookSpread > 0)
			{
				--s_session.bookSpread;
				s_session.playSound(-1, "book page");
			}
		}
		if (pad->pressed & (PSP_CTRL_RIGHT | PSP_CTRL_RTRIGGER))
		{
			s_bookPressedButton = 1;
			if (s_session.bookSpread + 1 < pageCount)
			{
				++s_session.bookSpread;
				s_session.playSound(-1, "book page2");
			}
		}
		if (pad->pressed & PSP_CTRL_CROSS)
			s_bookPressedButton = 2;
		if (pad->pressed & PSP_CTRL_CIRCLE)
			s_bookPressedButton = 3;
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			const bool returnToInventory = s_session.bookFromItems && s_session.bookRef < 0;
			s_session.closeScreen();
			s_session.bookFromItems = false;
			s_bookText.clear();
			s_bookKey.clear();
			s_bookPages.clear();
	s_scrollLines.clear();
			pspFreeBookArt();
			if (returnToInventory)
				s_session.screen = SCR_INVENTORY;
		}
		else if ((pad->released & PSP_CTRL_CROSS) && s_session.bookRef >= 0
			&& s_session.bookRef < static_cast<int>(s_session.w.refs.size())
			&& s_session.w.refs[s_session.bookRef].visible())
		{
			const int ref = s_session.bookRef;
			s_session.closeScreen();
			pspFreeBookArt();
			s_session.pickUp(ref);
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_JOURNAL)
	{
		std::vector<int> categoryCounts;
		const std::vector<std::string> topicNames = s_journalTab ? pspJournalTopics(s_session) : std::vector<std::string>();
		const std::vector<int> emptyEntries;
		const std::vector<int>& entries = s_journalTab ? emptyEntries
			: pspJournalEntries(s_session, s_journalCategory, &categoryCounts);
		const int count = s_journalTab ? static_cast<int>(topicNames.size())
			: static_cast<int>(entries.size());
		if (pad->pressed & PSP_CTRL_TRIANGLE)
		{
			s_journalTab = 1 - s_journalTab;
			s_journalTopicOpen = false;
			s_journalFocus = s_journalScroll = 0;
			s_journalListScroll = 0;
			s_journalCurrent = -100;
		}
		if (!s_journalTab && (pad->pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) && !categoryCounts.empty())
		{
			const int categories = static_cast<int>(categoryCounts.size());
			const int direction = (pad->pressed & PSP_CTRL_RIGHT) ? 1 : -1;
			for (int step = 0; step < categories; ++step)
			{
				const int candidate = (s_journalCategory + direction * (step + 1) + categories * 2) % categories;
				if (categoryCounts[candidate] > 0)
				{
					s_journalCategory = candidate;
					s_journalFocus = s_journalScroll = 0;
					s_journalCurrent = -100;
					break;
				}
			}
		}
		if (count > 0 && (!s_journalTab || !s_journalTopicOpen) && (pad->pressed & PSP_CTRL_UP))
		{
			s_journalFocus = std::max(0, s_journalFocus - 1);
			s_journalScroll = 0;
		}
		if (count > 0 && (!s_journalTab || !s_journalTopicOpen) && (pad->pressed & PSP_CTRL_DOWN))
		{
			s_journalFocus = std::min(count - 1, s_journalFocus + 1);
			s_journalScroll = 0;
		}
		if (s_journalTab && !s_journalTopicOpen)
		{
			if (s_journalFocus < s_journalListScroll)
				s_journalListScroll = s_journalFocus;
			if (s_journalFocus >= s_journalListScroll + 10)
				s_journalListScroll = s_journalFocus - 9;
			if (pad->released & PSP_CTRL_CROSS)
			{
				s_journalTopicOpen = true;
				s_journalScroll = 0;
				s_journalCurrent = -100;
			}
		}
		if (!s_journalTab && count > 0)
		{
			const std::vector<std::string>& links = pspJournalEntryLinks(s_session, entries[s_journalFocus]);
			if (!links.empty() && (pad->pressed & PSP_CTRL_SQUARE))
				s_journalLinkFocus = (s_journalLinkFocus + 1) % static_cast<int>(links.size());
			if (!links.empty() && (pad->released & PSP_CTRL_CROSS))
			{
				const std::string target = links[s_journalLinkFocus % links.size()];
				std::vector<std::string> topics = pspJournalTopics(s_session);
				auto found = std::find(topics.begin(), topics.end(), target);
				if (found == topics.end())
				{
					s_session.journalSearch.clear();
					topics = pspJournalTopics(s_session);
					found = std::find(topics.begin(), topics.end(), target);
				}
				if (found != topics.end())
				{
					s_journalTab = 1;
					s_journalTopicOpen = true;
					s_journalFocus = static_cast<int>(found - topics.begin());
					s_journalScroll = 0;
					s_journalCurrent = -100;
				}
			}
		}
		const int maxScroll = std::max(0, static_cast<int>(s_journalLines.size()) - 10);
		if ((pad->pressed & PSP_CTRL_LTRIGGER) && s_journalScroll > 0)
			--s_journalScroll;
		if ((pad->pressed & PSP_CTRL_RTRIGGER) && s_journalScroll < maxScroll)
			++s_journalScroll;
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			if (s_journalTab && s_journalTopicOpen)
			{
				s_journalTopicOpen = false;
				s_journalScroll = 0;
				s_journalCurrent = -100;
			}
			else
			{
				const bool back = s_hubBack;
				s_hubBack = false;
				s_session.closeScreen();
				pspFreeBookArt();
				if (back)
				{
					s_session.openScreen(SCR_GAMEMENU);
					pspLoadMenuTexture();
				}
			}
		}
		if (pad->pressed & PSP_CTRL_SELECT)
		{
			s_nameBuffer = s_session.journalSearch;
			s_nameCursor = 0;
			s_session.wantText = Session::TEXT_SEARCH;
			s_session.wantName = true;
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_CLASS_CREATE)
	{
		ensurePspClassDraft(s_session);
		if (s_classTextTarget >= 0)
		{
			int row = s_classKeyboardCursor / 6, column = s_classKeyboardCursor % 6;
			if (pad->pressed & PSP_CTRL_LEFT) column = (column + (row == 4 ? 4 : 5)) % (row == 4 ? 5 : 6);
			if (pad->pressed & PSP_CTRL_RIGHT) column = (column + 1) % (row == 4 ? 5 : 6);
			if (pad->pressed & PSP_CTRL_UP) row = (row + 4) % 5;
			if (pad->pressed & PSP_CTRL_DOWN) row = (row + 1) % 5;
			column = std::min(column, row == 4 ? 4 : 5);
			s_classKeyboardCursor = row * 6 + column;
			if (pad->released & PSP_CTRL_CIRCLE)
			{
				if (!s_classTextBuffer.empty()) s_classTextBuffer.pop_back();
			}
			else if (pad->pressed & PSP_CTRL_SQUARE)
				s_classTextTarget = -1;
			else if ((pad->pressed & PSP_CTRL_START) || ((pad->released & PSP_CTRL_CROSS) && s_classKeyboardCursor == 28))
				commitPspClassText(s_session);
			else if ((pad->released & PSP_CTRL_CROSS) && s_classKeyboardCursor == 27)
			{
				if (!s_classTextBuffer.empty()) s_classTextBuffer.pop_back();
			}
			else if ((pad->released & PSP_CTRL_CROSS) && s_classKeyboardCursor == 26)
			{
				if (!s_classTextBuffer.empty() && s_classTextBuffer.back() != ' ')
					s_classTextBuffer.push_back(' ');
			}
			else if ((pad->released & PSP_CTRL_CROSS) && s_classKeyboardCursor < 26)
			{
				const size_t limit = s_classTextTarget == PSP_CF_NAME ? 24 : 96;
				if (s_classTextBuffer.size() < limit)
					s_classTextBuffer.push_back(static_cast<char>('A' + s_classKeyboardCursor));
			}
		}
		else if (s_classPicking >= 0)
		{
			const int count = pspClassChoiceCount(s_classPicking);
			if (pad->pressed & PSP_CTRL_UP) s_classOption = (s_classOption + count - 1) % count;
			if (pad->pressed & PSP_CTRL_DOWN) s_classOption = (s_classOption + 1) % count;
			if (pad->released & PSP_CTRL_CIRCLE)
				s_classPicking = -1;
			else if (pad->released & PSP_CTRL_CROSS)
				choosePspClassOption(s_session);
		}
		else
		{
			if (pad->pressed & PSP_CTRL_UP) s_classField = (s_classField + PSP_CF_OK) % (PSP_CF_OK + 1);
			if (pad->pressed & PSP_CTRL_DOWN) s_classField = (s_classField + 1) % (PSP_CF_OK + 1);
			if (pad->released & PSP_CTRL_CIRCLE)
				s_session.openScreen(SCR_CLASS_METHOD);
			else if (pad->released & PSP_CTRL_CROSS)
			{
				if (s_classField == PSP_CF_NAME || s_classField == PSP_CF_DESC)
				{
					s_classTextTarget = s_classField;
					s_classTextBuffer = s_classField == PSP_CF_NAME ? s_session.classDraft.name : s_session.classDraft.desc;
					s_classKeyboardCursor = 28;
				}
				else if (s_classField == PSP_CF_BACK)
					s_session.openScreen(SCR_CLASS_METHOD);
				else if (s_classField == PSP_CF_OK)
				{
					ClassDef& draft = s_session.classDraft;
					draft.id = kCustomClassId;
					draft.playable = true;
					s_session.w.stats.customClass = draft;
					s_session.w.stats.cls = draft.id;
					s_session.w.recomputeStats();
					pspLogf("chargen: custom class %s", draft.name.c_str());
					s_session.closeScreen();
				}
				else
				{
					s_classPicking = s_classField;
					s_classOption = pspClassCurrentChoice(s_session.classDraft, s_classField);
				}
			}
		}
		actions = PlayerInput{};
	}
	else if (pspChargenScreen(s_session.screen))
	{
		resetChargenFocus(s_session);
		const int count = static_cast<int>(pspChargenRows(s_session).size());
		if (s_session.screen == SCR_RACE)
		{
			// (the 3DS race screen: list + face/hair/sex; the C-stick turned the face there, the nub does here)
			s_session.previewSpin += pad->stick_x * 2.6f * step;
			auto applyRace = [&]() {
				const std::vector<std::string> rows = pspChargenRows(s_session);
				if (s_chargenFocus < 0 || s_chargenFocus >= static_cast<int>(rows.size()))
					return;
				for (const RaceDef& race : s_session.w.game.races)
					if (race.playable && race.name == rows[s_chargenFocus])
					{
						if (lower(s_session.w.stats.race) != lower(race.id))
						{
							s_session.w.stats.head.clear();
							s_session.w.stats.hair.clear();
						}
						s_session.w.stats.race = race.id;
						s_session.w.recomputeStats();
						return;
					}
			};
			auto stepAppearance = [&](bool hair, int delta) {
				const auto* choices = playerHeadChoices(s_session.w, hair);
				if (!choices || choices->empty())
					return;
				const int n = static_cast<int>(choices->size());
				std::string& chosen = hair ? s_session.w.stats.hair : s_session.w.stats.head;
				int cur = -1;
				for (int k = 0; k < n; ++k)
					if ((*choices)[k].first.str() == chosen)
					{
						cur = k;
						break;
					}
				cur = cur < 0 ? (delta > 0 ? 0 : n - 1) : (cur + delta + n) % n;
				chosen = (*choices)[cur].first.str();
				s_session.w.recomputeStats();
				s_session.playSound(-1, "Menu Click");
			};
			const int raceCount = static_cast<int>(pspChargenRows(s_session).size());
			if (raceCount > 0 && (pad->pressed & PSP_CTRL_UP))
			{
				s_chargenFocus = (s_chargenFocus + raceCount - 1) % raceCount;
				applyRace();
			}
			if (raceCount > 0 && (pad->pressed & PSP_CTRL_DOWN))
			{
				s_chargenFocus = (s_chargenFocus + 1) % raceCount;
				applyRace();
			}
			s_session.previewSpin += pad->stick_x * 2.6f * step;
			if (pad->pressed & PSP_CTRL_LEFT) stepAppearance(false, -1);
			if (pad->pressed & PSP_CTRL_RIGHT) stepAppearance(false, +1);
			if (pad->pressed & PSP_CTRL_LTRIGGER) stepAppearance(true, -1);
			if (pad->pressed & PSP_CTRL_RTRIGGER) stepAppearance(true, +1);
			if (pad->pressed & PSP_CTRL_SQUARE)
			{
				if (s_session.w.stats.female)
				{
					s_session.w.stats.female = false;
					s_session.w.stats.head.clear();
					s_session.w.stats.hair.clear();
					s_session.w.recomputeStats();
				}
			}
			if (pad->pressed & PSP_CTRL_TRIANGLE)
			{
				if (!s_session.w.stats.female)
				{
					s_session.w.stats.female = true;
					s_session.w.stats.head.clear();
					s_session.w.stats.hair.clear();
					s_session.w.recomputeStats();
				}
			}
			if (pad->released & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE))
			{
				applyRace();
				pspLogf("chargen: race %s %s", s_session.w.stats.race.c_str(),
					s_session.w.stats.female ? "female" : "male");
				s_session.closeScreen();
			}
			actions = PlayerInput{};
		}
		else
		{
			if (count > 0 && (pad->pressed & PSP_CTRL_UP))
				s_chargenFocus = (s_chargenFocus + count - 1) % count;
			if (count > 0 && (pad->pressed & PSP_CTRL_DOWN))
				s_chargenFocus = (s_chargenFocus + 1) % count;
			if ((pad->released & PSP_CTRL_CROSS) && count > 0)
				acceptChargenChoice(s_session);
			actions = PlayerInput{};
		}
	}
	else if (s_session.screen == SCR_GAMEMENU)
	{
		if (s_menuMode == 1 || s_menuMode == 2)
		{
			const int count = static_cast<int>(s_saveChoices.size());
			if (count > 0 && (pad->pressed & PSP_CTRL_UP))
				s_saveFocus = (s_saveFocus + count - 1) % count;
			if (count > 0 && (pad->pressed & PSP_CTRL_DOWN))
				s_saveFocus = (s_saveFocus + 1) % count;
			if (pad->released & PSP_CTRL_CIRCLE)
			{
				const bool returnToDeath = s_menuMode == 2;
				s_menuMode = 0;
				if (returnToDeath)
					s_session.screen = SCR_DEATH;
				else
					pspLoadMenuTexture();
			}
			else if ((pad->released & PSP_CTRL_CROSS) && count > 0)
			{
				pspRequestStartGame(s_saveChoices[s_saveFocus].path.c_str());
			}
		}
		else if (s_confirmAction >= 0)
		{
			if (pad->pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT | PSP_CTRL_UP | PSP_CTRL_DOWN))
				s_confirmFocus = 1 - s_confirmFocus;
			if (pad->released & PSP_CTRL_CIRCLE)
				s_confirmAction = -1;
			else if (pad->released & PSP_CTRL_CROSS)
			{
				if (s_confirmFocus == 0)
					s_confirmAction = -1;
				else if (s_confirmAction == PSP_MENU_NEW)
					pspRequestStartGame(nullptr);
				else if (s_confirmAction == PSP_MENU_SAVE)
				{
					s_confirmAction = -1;
					pspPerformSave();
				}
				else if (s_confirmAction == PSP_MENU_EXIT)
					pspBackToTitle();
			}
		}
		else
		{
			PspMenuItem items[16];
			const int n = pspMenuItems(true, items);
			if (n <= 0)
				s_titleFocus = 0;
			else
			{
				if (s_titleFocus >= n)
					s_titleFocus = 0;
				const int rows = 6;
				const int col = s_titleFocus / rows, row = s_titleFocus % rows;
				if (pad->pressed & PSP_CTRL_UP)
					s_titleFocus = col * rows + (row + rows - 1) % rows;
				if (pad->pressed & PSP_CTRL_DOWN)
					s_titleFocus = col * rows + (row + 1) % rows;
				if (pad->pressed & PSP_CTRL_LEFT)
					s_titleFocus = row;
				if (pad->pressed & PSP_CTRL_RIGHT)
					s_titleFocus = rows + row;
			}
			if (pad->released & PSP_CTRL_CIRCLE)
			{
				s_menuMode = 0;
				s_confirmAction = -1;
				s_hubBack = false;
				pspFreeMenuTexture();
				s_session.toggleGameMenu();
			}
			else if (n > 0 && (pad->released & PSP_CTRL_CROSS))
			{
				logf("menu: game action %d (%s)", items[s_titleFocus].action,
					items[s_titleFocus].enabled ? "enabled" : "unavailable");
				if (items[s_titleFocus].enabled)
				switch (items[s_titleFocus].action)
				{
				case PSP_MENU_RETURN:
					s_menuMode = 0;
					s_hubBack = false;
					pspFreeMenuTexture();
					s_session.toggleGameMenu();
					break;
				case PSP_MENU_NEW:
					s_confirmAction = PSP_MENU_NEW;
					s_confirmFocus = 0;
					break;
				case PSP_MENU_SAVE:
					s_menuNotice = false;
					s_confirmAction = PSP_MENU_SAVE;
					s_confirmFocus = 0;
					break;
				case PSP_MENU_LOAD:
					s_saveChoices = savesList(s_dataRoot.c_str());
					s_saveFocus = 0;
					s_menuMode = 1;
					break;
				case PSP_MENU_OPTIONS:
					s_optionsTab = 0;
					s_optionsFocus = 0;
					s_session.openScreen(SCR_OPTIONS);
					break;
				case PSP_MENU_EXIT:
					s_confirmAction = PSP_MENU_EXIT;
					s_confirmFocus = 0;
					break;
				case PSP_MENU_ITEMS:
				case PSP_MENU_MAGIC:
				case PSP_MENU_JOURNAL:
				case PSP_MENU_MAP:
				case PSP_MENU_STATS:
				{
					const int action = items[s_titleFocus].action;
					const Screen next = action == PSP_MENU_ITEMS ? SCR_INVENTORY
						: action == PSP_MENU_MAGIC ? SCR_MAGIC
						: action == PSP_MENU_JOURNAL ? SCR_JOURNAL
						: action == PSP_MENU_MAP ? SCR_MAP : SCR_STATS;
					s_menuMode = 0;
					s_confirmAction = -1;
					pspFreeMenuTexture();
					s_session.openScreen(next);
					s_hubBack = true;
					if (next == SCR_JOURNAL)
					{
						s_journalFocus = s_journalScroll = s_journalListScroll = 0;
						s_journalTopicOpen = false;
						s_journalCurrent = -100;
					}
					logf("menu: opened screen %d from the game menu", static_cast<int>(next));
					break;
				}
				case PSP_MENU_REST:
					// `openRest` opens the rest screen or says why it can't (not on solid ground, enemies near):
					// close the menu first so that notice shows on the HUD.
					s_menuMode = 0;
					s_confirmAction = -1;
					s_hubBack = false;
					pspFreeMenuTexture();
					s_session.closeScreen();
					s_session.openRest(false);
					break;
				default:
					break;
				}
			}
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_OPTIONS)
	{
		pspUpdateOptionsInput(pad, false);
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_ARREST)
	{
		const int count = pspArrestChoiceCount(s_session);
		if (s_arrestFocus >= count)
			s_arrestFocus = count - 1;
		if (count > 0 && (pad->pressed & PSP_CTRL_UP))
			s_arrestFocus = (s_arrestFocus + count - 1) % count;
		else if (count > 0 && (pad->pressed & PSP_CTRL_DOWN))
			s_arrestFocus = (s_arrestFocus + 1) % count;
		else if (pad->released & PSP_CTRL_CROSS)
			pspResolveArrest(s_session);
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_DEATH)
	{
		const int count = pspDeathChoiceCount(s_session);
		if (s_deathFocus >= count)
			s_deathFocus = count - 1;
		if (count > 0 && (pad->pressed & PSP_CTRL_UP))
			s_deathFocus = (s_deathFocus + count - 1) % count;
		else if (count > 0 && (pad->pressed & PSP_CTRL_DOWN))
			s_deathFocus = (s_deathFocus + 1) % count;
		else if (pad->released & PSP_CTRL_CROSS)
			pspChooseDeathAction(s_session);
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_END)
	{
		if (pad->released & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE))
			s_session.closeScreen();
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_STATS)
	{
		const int oldPage = s_statsPage;
		if (pad->pressed & PSP_CTRL_LTRIGGER)
			s_statsPage = (s_statsPage + 3) % 4;
		if (pad->pressed & PSP_CTRL_RTRIGGER)
			s_statsPage = (s_statsPage + 1) % 4;
		s_statsSkillTooltip = s_statsPage > 0 && (pad->held & PSP_CTRL_SELECT) != 0;
		if (s_statsPage != oldPage && s_statsPage > 0)
			s_statsSkillFocus = (s_statsPage - 1) * 9;
		else if (s_statsPage > 0)
		{
			const int first = (s_statsPage - 1) * 9;
			const int last = std::min(first + 9, 27);
			if (pad->pressed & PSP_CTRL_UP)
				s_statsSkillFocus = s_statsSkillFocus > first ? s_statsSkillFocus - 1 : last - 1;
			if (pad->pressed & PSP_CTRL_DOWN)
				s_statsSkillFocus = s_statsSkillFocus + 1 < last ? s_statsSkillFocus + 1 : first;
		}
		else if (pad->released & PSP_CTRL_CIRCLE)
		{
			const bool back = s_hubBack;
			s_hubBack = false;
			s_session.closeScreen();
			if (back)
			{
				s_session.openScreen(SCR_GAMEMENU);
				pspLoadMenuTexture();
			}
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_MAGIC)
	{
		const std::vector<std::string> choices = pspMagicChoices(s_session);
		const int count = static_cast<int>(choices.size());
		const bool selectHeld = (pad->held & PSP_CTRL_SELECT) != 0;
		const std::uint32_t directions = PSP_CTRL_UP | PSP_CTRL_RIGHT | PSP_CTRL_DOWN | PSP_CTRL_LEFT;
		const std::uint32_t pressedDirections = pad->pressed & directions;
		s_magicTooltip = selectHeld && !pressedDirections && count > 0;
		if (selectHeld && pressedDirections && count > 0)
		{
			int slot = -1;
			if (pressedDirections & PSP_CTRL_UP) slot = 0;
			else if (pressedDirections & PSP_CTRL_RIGHT) slot = 1;
			else if (pressedDirections & PSP_CTRL_DOWN) slot = 2;
			else if (pressedDirections & PSP_CTRL_LEFT) slot = 3;
			if (slot >= 0)
			{
				s_session.w.stats.quickKeys[slot] = "magic:" + choices[s_magicFocus];
				const std::string& id = choices[s_magicFocus];
				const std::string key = id.compare(0, 5, "item:") == 0 ? id.substr(5) : id;
				const Object* object = s_session.w.game.object(key);
				const auto spell = s_session.w.game.spells.find(key);
				const std::string name = object ? object->name.str()
					: spell != s_session.w.game.spells.end() ? spell->second.name : key;
				s_session.notify("Quick key assigned: " + name);
				s_session.playSound(-1, "Menu Click");
			}
		}
		else if (count > 0 && (pad->pressed & PSP_CTRL_UP))
			s_magicFocus = (s_magicFocus + count - 1) % count;
		else if (count > 0 && (pad->pressed & PSP_CTRL_DOWN))
			s_magicFocus = (s_magicFocus + 1) % count;
		else if (count > 0 && (pad->released & PSP_CTRL_CROSS))
		{
			const std::string& id = choices[s_magicFocus];
			s_session.w.stats.selectedSpell = id;
			const std::string key = id.compare(0, 5, "item:") == 0 ? id.substr(5) : id;
			const Object* object = s_session.w.game.object(key);
			const auto spell = s_session.w.game.spells.find(key);
			const std::string name = object ? object->name.str()
				: spell != s_session.w.game.spells.end() ? spell->second.name : key;
			s_session.notify(name + " is ready");
			const bool back = s_hubBack;
			s_hubBack = false;
			s_session.closeScreen();
			if (back)
			{
				s_session.openScreen(SCR_GAMEMENU);
				pspLoadMenuTexture();
			}
		}
		else if (pad->released & PSP_CTRL_CIRCLE)
		{
			const bool back = s_hubBack;
			s_hubBack = false;
			s_session.closeScreen();
			if (back)
			{
				s_session.openScreen(SCR_GAMEMENU);
				pspLoadMenuTexture();
			}
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_MAP)
	{
		// The first time the map opens, its view is centred as the original's: on the interior's map bounds, or on the
		// player outdoors (the Square toggle below switches local/world and re-centres afterwards).
		if (s_mapHomeExtent <= 0.0f)
		{
			s_mapGlobal = false;
			s_mapCenterX = s_session.w.player.feet[0];
			s_mapCenterY = s_session.w.player.feet[1];
			s_mapHomeExtent = 12288.0f;
			const bool interior = s_session.w.current >= 0
				&& static_cast<size_t>(s_session.w.current) < s_session.w.cells.size()
				&& s_session.w.cells[s_session.w.current].interior;
			if (interior)
			{
				float minXY[2], size = 0.0f;
				if (pspInteriorMapBounds(s_session.w.here(), minXY, size))
				{
					s_mapCenterX = minXY[0] + size * 0.5f;
					s_mapCenterY = minXY[1] + size * 0.5f;
					s_mapHomeExtent = size * (480.0f / 272.0f) * 1.05f;
				}
			}
			s_mapExtent = s_mapHomeExtent;
		}
		const float mapHeight = s_mapExtent * (272.0f / 480.0f);
		const float pan = s_mapExtent * 0.08f;
		if (pad->pressed & PSP_CTRL_LEFT) s_mapCenterX -= pan;
		if (pad->pressed & PSP_CTRL_RIGHT) s_mapCenterX += pan;
		if (pad->pressed & PSP_CTRL_UP) s_mapCenterY += mapHeight * 0.08f;
		if (pad->pressed & PSP_CTRL_DOWN) s_mapCenterY -= mapHeight * 0.08f;
		if (pad->pressed & PSP_CTRL_LTRIGGER)
			s_mapExtent = std::max(s_mapHomeExtent * 0.15f, s_mapExtent * 0.8f);
		if (pad->pressed & PSP_CTRL_RTRIGGER)
			s_mapExtent = std::min(s_mapHomeExtent * 2.0f, s_mapExtent * 1.25f);
		if ((pad->pressed & PSP_CTRL_SQUARE) && !s_session.w.game.map.file.empty())
		{
			s_mapGlobal = !s_mapGlobal;
			const MapDef& map = s_session.w.game.map;
			if (s_mapGlobal)
			{
				s_mapCenterX = map.originX + map.width * map.unitsPerPixel * 0.5f;
				s_mapCenterY = map.originY + map.height * map.unitsPerPixel * 0.5f;
				s_mapHomeExtent = std::max(map.width * map.unitsPerPixel,
					map.height * map.unitsPerPixel * (480.0f / 272.0f)) * 1.05f;
			}
			else
			{
				s_mapCenterX = s_session.w.player.feet[0];
				s_mapCenterY = s_session.w.player.feet[1];
				s_mapHomeExtent = 12288.0f;
			const bool interior = s_session.w.current >= 0
				&& static_cast<size_t>(s_session.w.current) < s_session.w.cells.size()
				&& s_session.w.cells[s_session.w.current].interior;
			if (interior)
			{
				float minXY[2], size = 0.0f;
				if (pspInteriorMapBounds(s_session.w.here(), minXY, size))
				{
					s_mapCenterX = minXY[0] + size * 0.5f;
					s_mapCenterY = minXY[1] + size * 0.5f;
					s_mapHomeExtent = size * (480.0f / 272.0f) * 1.05f;
				}
			}
			}
			s_mapExtent = s_mapHomeExtent;
		}
		if (pad->pressed & PSP_CTRL_TRIANGLE)
		{
			s_mapCenterX = s_session.w.player.feet[0];
			s_mapCenterY = s_session.w.player.feet[1];
		}
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			const bool back = s_hubBack;
			s_hubBack = false;
			s_session.closeScreen();
			if (back)
			{
				s_session.openScreen(SCR_GAMEMENU);
				pspLoadMenuTexture();
			}
		}
		actions = PlayerInput{};
	}
	s_dbgMoveX = actions.moveX;
	s_dbgMoveY = actions.moveY;
	s_dbgLookX = actions.lookX;
	s_dbgLookY = actions.lookY;
#if defined(MWPSP_AUTOINPUT)
	if (s_forceDoorIndex < s_forceDoors.size() && s_loaded && s_session.screen == SCR_NONE
		&& s_session.messages.empty() && s_session.travelCell < 0)
	{
		const std::string id = s_forceDoors[s_forceDoorIndex++];
		const int ref = s_session.w.findRefAnywhere(id);
		if (ref >= 0)
		{
			logf("force-door: activating %s ref %d", id.c_str(), ref);
			s_session.playerActivate(ref);
		}
		else
			logf("force-door: no reference %s", id.c_str());
	}
#endif
#if defined(MWPSP_AUTOINPUT)
	// Verification route: skip the character-creation panels and let the pad drive a cell directly (verification
	// builds only). Used to reproduce renderer issues on the ship without playing the whole opening.
	{
		static bool skipChargen = false, skipChargenTried = false;
		if (!skipChargenTried)
		{
			skipChargenTried = true;
			if (FILE* f = fopen("host0:/mwpsp-force-skipchargen.txt", "r"))
			{
				fclose(f);
				skipChargen = true;
				logf("psp runtime: force-skipchargen");
			}
		}
		if (skipChargen)
		{
			if (s_session.wantName)
			{
				s_session.setName("Test");
				s_session.wantName = false;
			}
			s_session.pendingMenus.clear();
			if (pspChargenScreen(s_session.screen) || s_session.screen == SCR_DIALOGUE)
				s_session.closeScreen();
			s_session.w.controlsEnabled = true;
			s_session.w.controlsOff = 0;
		}
	}
#endif
#if defined(MWPSP_AUTOINPUT)
	// Verification route: host0:/mwpsp-force-setup.txt applies the testdrive setup vocabulary (GIVE, JOURNAL,
	// JOIN, LEVEL, GLOBAL) once the starting cell is loaded, so full-content dialogue/quest runs start from the
	// state a previous chapter or a manual playthrough would have reached. Verification builds only; never saved.
	{
		static bool forceSetupTried = false;
		if (!forceSetupTried && s_loaded && s_session.w.current >= 0)
		{
			forceSetupTried = true;
			if (FILE* f = fopen("host0:/mwpsp-force-setup.txt", "r"))
			{
				World& world = s_session.w;
				char line[256];
				while (fgets(line, sizeof(line), f))
				{
					size_t len = std::strlen(line);
					while (len && (line[len - 1] == '\n' || line[len - 1] == '\r' || line[len - 1] == ' '))
						line[--len] = 0;
					if (!len || line[0] == '#')
						continue;
					char* rest = std::strchr(line, ':');
					if (!rest)
					{
						logf("psp runtime: setup ignoring bad line %s", line);
						continue;
					}
					*rest++ = 0;
					const std::string cmd = lower(line);
					const std::string arg = rest;
					const size_t colon = arg.find(':');
					const std::string first = colon == std::string::npos ? arg : arg.substr(0, colon);
					const std::string second = colon == std::string::npos ? std::string() : arg.substr(colon + 1);
					if (cmd == "give")
					{
						const Object* obj = world.game.object(first);
						if (!obj)
						{
							std::string spaced = first;
							for (char& ch : spaced)
								if (ch == '_') ch = ' ';
							obj = world.game.object(spaced);
						}
						if (!obj)
						{
							logf("psp runtime: setup no item %s", first.c_str());
							continue;
						}
						const bool ammo = obj->recType == REC_WEAP && obj->subtype >= 12;
						const int requested = second.empty() ? 0 : std::atoi(second.c_str());
						const int want = requested > 0 ? requested : ammo ? 50 : 1;
						if (want > 0)
							world.addItem(obj->id, want);
						const bool wearable = obj->recType == REC_WEAP || obj->recType == REC_ARMO
							|| obj->recType == REC_CLOT || obj->recType == REC_LIGH
							|| obj->recType == REC_LOCK || obj->recType == REC_PROB;
						for (size_t k = 0; k < world.inventory.size() && wearable; k++)
							if (lower(world.inventory[k].id) == lower(obj->id))
								s_session.equipItem(static_cast<int>(k), true);
						logf("psp runtime: setup gave %s x%d%s", obj->id.c_str(), want, wearable ? " (equipped)" : "");
					}
					else if (cmd == "skill")
					{
						int index = -1;
						bool numeric = !first.empty();
						for (char ch : first)
							if (ch < '0' || ch > '9')
								numeric = false;
						if (numeric)
							index = std::atoi(first.c_str());
						else
							for (int k = 0; k < 27; k++)
								if (lower(skillName(world, k)) == lower(first))
									index = k;
						if (index < 0 || index >= 27)
						{
							logf("psp runtime: setup no skill %s", first.c_str());
							continue;
						}
						const int value = std::atoi(second.c_str());
						world.stats.skills[index] = value;
						world.stats.skillBonus[index] = value - world.stats.skillCreation[index];
						logf("psp runtime: setup skill %s = %d", skillName(world, index).c_str(), value);
					}
					else if (cmd == "spell")
					{
						auto it = world.game.spells.find(lower(first));
						if (it == world.game.spells.end())
							it = world.game.spells.find(first);
						if (it == world.game.spells.end())
						{
							logf("psp runtime: setup no spell %s", first.c_str());
							continue;
						}
						bool known = false;
						for (const std::string& id : world.stats.spells)
							if (lower(id) == lower(it->first))
								known = true;
						if (!known)
							world.stats.spells.push_back(it->first);
						if (world.stats.selectedSpell.empty())
							world.stats.selectedSpell = it->first;
						logf("psp runtime: setup spell %s (known %zu, selected %s)", it->first.c_str(),
							world.stats.spells.size(), world.stats.selectedSpell.c_str());
					}
					else if (cmd == "journal")
					{
						if (colon == std::string::npos)
						{
							logf("psp runtime: setup journal needs quest:index");
							continue;
						}
						const int index = std::atoi(second.c_str());
						world.setJournal(first, index);
						logf("psp runtime: setup journal %s = %d", first.c_str(), index);
					}
					else if (cmd == "join")
					{
						const int rank = second.empty() ? 0 : std::atoi(second.c_str());
						const std::string faction = lower(first);
						world.pcRank[faction] = rank;
						world.pcExpelled.erase(faction);
						logf("psp runtime: setup joined %s at rank %d", faction.c_str(), rank);
					}
					else if (cmd == "level")
					{
						world.stats.level = std::atoi(first.c_str());
						logf("psp runtime: setup level %d", world.stats.level);
					}
					else if (cmd == "global")
					{
						if (colon == std::string::npos)
						{
							logf("psp runtime: setup global needs name:value");
							continue;
						}
						const float value = static_cast<float>(std::atof(second.c_str()));
						world.setGlobal(lower(first), value);
						logf("psp runtime: setup global %s = %g", first.c_str(), (double)value);
					}
					else if (cmd == "tp")
					{
						float x = 0.0f, y = 0.0f, z = 0.0f, yawDeg = 0.0f;
						if (std::sscanf(arg.c_str(), "%f:%f:%f:%f", &x, &y, &z, &yawDeg) < 3)
						{
							logf("psp runtime: setup tp needs x:y:z[:yaw]");
							continue;
						}
						Player& p = world.player;
						p.feet[0] = x;
						p.feet[1] = y;
						p.feet[2] = z;
						p.yaw = yawDeg * 3.14159265f / 180.0f;
						p.pitch = 0.0f;
						p.vz = 0.0f;
						p.fallTop = p.feet[2];
						p.landedFall = 0.0f;
						logf("psp runtime: setup tp %.0f %.0f %.0f yaw %.0f", x, y, z, yawDeg);
					}
					else if (cmd == "roll")
					{
						s_session.persuadeRoll = std::atoi(first.c_str());
						logf("psp runtime: setup roll %d", s_session.persuadeRoll);
					}
					else if (cmd == "kill")
					{
						const int ref = world.findRefAnywhere(first);
						if (ref < 0)
						{
							logf("psp runtime: setup no reference %s", first.c_str());
							continue;
						}
						if (!world.refs[ref].dead)
							s_session.killNpc(ref, false);
						logf("psp runtime: setup killed %s ref %d", first.c_str(), ref);
					}
					else if (cmd == "aim")
					{
						const int ref = world.findRefAnywhere(first);
						if (ref < 0)
						{
							logf("psp runtime: setup no reference %s", first.c_str());
							continue;
						}
						const Ref& r = world.refs[ref];
						Player& p = world.player;
						const float eye[3] = { p.feet[0], p.feet[1], playerEyeZ(p) };
						const float cx = 0.5f * (r.boxMin[0] + r.boxMax[0]);
						const float cy = 0.5f * (r.boxMin[1] + r.boxMax[1]);
						const float cz = 0.5f * (r.boxMin[2] + r.boxMax[2]);
						const float dx = cx - eye[0], dy = cy - eye[1], dz = cz - eye[2];
						p.yaw = std::atan2(dx, dy);
						p.pitch = std::atan2(dz, std::sqrt(dx * dx + dy * dy));
						logf("psp runtime: setup aim %s ref %d yaw %.0f pitch %.0f", first.c_str(), ref,
							p.yaw * 180.0f / 3.14159265f, p.pitch * 180.0f / 3.14159265f);
					}
					else if (cmd == "god")
					{
						const bool on = s_session.toggleGodMode();
						logf("psp runtime: setup god %s", on ? "on" : "off");
					}
					else if (cmd == "enable" || cmd == "disable")
					{
						const int ref = world.findRefAnywhere(first);
						if (ref < 0)
						{
							logf("psp runtime: setup no reference %s", first.c_str());
							continue;
						}
						const bool enabled = cmd == "enable";
						world.setEnabled(ref, enabled);
						logf("psp runtime: setup %s %s ref %d", enabled ? "enabled" : "disabled", first.c_str(), ref);
					}
					else
						logf("psp runtime: setup ignoring directive %s", cmd.c_str());
				}
				fclose(f);
			}
		}
	}
#endif
	s_session.update(actions, s_session.worldPaused() ? 0.0f : step);
#if defined(MWPSP_AUTOINPUT)
	if (forceWeather >= 0)
		s_session.w.forceWeather(forceWeather);
	if (forceHour >= 0.0f && forceHour <= 24.0f)
		s_session.w.gameHour = forceHour;
#endif
	// Hit indicators rise and fade like the world: their clock moves here once a frame (the HUD has no time of its own,
	// and the 3DS ticks them while drawing its two eyes).
	{
		const float indicatorDt = s_session.worldPaused() ? 0.0f : step;
		for (size_t i = 0; i < s_session.indicators.size();)
		{
			auto& d = s_session.indicators[i];
			d.y -= 0.1f * 272.0f * indicatorDt;
			d.timer -= indicatorDt;
			if (d.timer <= 0.0f)
				s_session.indicators.erase(s_session.indicators.begin() + i);
			else
				++i;
		}
	}
	if (s_session.travelCell >= 0)
		pspRequestTravel();
	if (s_session.wantReload)
	{
		const std::string path = s_session.reloadPath;
		s_session.wantReload = false;
		pspRequestRestart(path);
	}
	pspUiThemeTick();          // the screen may have changed this frame
	if (screenBeforeFrame == SCR_MAP && s_session.screen != SCR_MAP)
	{
		pspFreeWorldMapTextures();
#if defined(MWPSP_PROFILE)
		logf("map: released world map textures after closing the map");
#endif
	}
	return 1;
}

// The second's update and draw breakdown (mwbase/sessiontypes.hpp's PROF_* and psp/render_profile.hpp's PSP_RP_*), then
// a fresh count. main.c calls this with the frame count its own line reports.
extern "C" void pspCellRuntimeLogProfile(unsigned int frames)
{
#if !defined(MWPSP_PROFILE)
	// (the counters are cheap; the report is kilobytes a second, so a build that doesn't ask for it clears them quietly)
	if (frames)
	{
		for (float& p : g_profParts)
			p = 0.0f;
		for (float& p : g_pspRenderProfile)
			p = 0.0f;
	}
	(void)frames;
#else
	if (!frames)
		return;
	const float n = static_cast<float>(frames);
	const float* pp = g_profParts;
	const float* rp = g_pspRenderProfile;
	logf("profile update per frame: world %.2f player %.2f stream %.2f ai %.2f scripts %.2f other %.2f "
		"detect %.2f fx %.2f greet %.2f sound %.2f tail %.2f ms",
		pp[PROF_WORLD] / n, pp[PROF_PLAYER] / n, pp[PROF_STREAM] / n,
		(pp[PROF_AI] - pp[PROF_DETECT] - pp[PROF_FX]) / n, pp[PROF_SCRIPTS] / n, pp[PROF_OTHER] / n,
		pp[PROF_DETECT] / n, pp[PROF_FX] / n, pp[PROF_GREET] / n, pp[PROF_SOUND] / n, pp[PROF_TAIL] / n);
	logf("profile sound per frame: loops/weather/music %.2f region %.2f stream %.2f ms (read %.2f submit %.2f)", pp[PROF_SOUND_LOOPS] / n,
		pp[PROF_SOUND_REGION] / n, pp[PROF_SOUND_PUMP] / n, pp[PROF_SOUND_READ] / n, pp[PROF_SOUND_SUBMIT] / n);
	logf("profile other per frame: screens %.2f controls %.2f scene %.2f aim %.2f viewmodel %.2f gravity %.2f "
		"effects %.2f ms",
		pp[PROF_O_SCREENS] / n, pp[PROF_O_CONTROLS] / n, pp[PROF_O_SCENE] / n, pp[PROF_O_AIM] / n,
		pp[PROF_O_VIEWMODEL] / n, pp[PROF_O_GRAVITY] / n, pp[PROF_O_EFFECTS] / n);
	logf("profile draw per frame: setup %.2f cell %.2f shared %.2f actors %.2f doors %.2f effects %.2f "
		"transparent %.2f tail %.2f viewmodel %.2f ms; of the draws expand %.2f state %.2f, deform %.2f; "
		"GE list flushes %.1f",
		rp[PSP_RP_SETUP] / n, rp[PSP_RP_CELL] / n, rp[PSP_RP_SHARED] / n, rp[PSP_RP_ACTORS] / n,
		rp[PSP_RP_DOORS] / n, rp[PSP_RP_EFFECTS] / n, rp[PSP_RP_TRANSPARENT] / n, rp[PSP_RP_TAIL] / n,
		rp[PSP_RP_VIEWMODEL] / n, rp[PSP_RP_EXPAND] / n, rp[PSP_RP_STATE] / n, rp[PSP_RP_DEFORM] / n,
		(double)g_pspDrawListFlushes / n);
	logf("profile guard triangles per frame: checked %.0f clipped %.0f culled %.0f",
		rp[PSP_RP_CHECKED] / n, rp[PSP_RP_CLIPPED] / n, rp[PSP_RP_CULLED] / n);
	logf("profile submitted per frame: draws %lu triangles %lu (cell %lu/%lu neighbor %lu/%lu distant %lu/%lu actors %lu/%lu doors %lu/%lu decals %lu/%lu transparent %lu/%lu)",
		static_cast<unsigned long>(g_pspProfileDrawCalls / frames), static_cast<unsigned long>(g_pspProfileTriangles / frames),
		static_cast<unsigned long>(g_pspProfilePassDraws[PSP_PASS_CELL] / frames), static_cast<unsigned long>(g_pspProfilePassTris[PSP_PASS_CELL] / frames),
		static_cast<unsigned long>(g_pspProfilePassDraws[PSP_PASS_NEIGHBOR] / frames), static_cast<unsigned long>(g_pspProfilePassTris[PSP_PASS_NEIGHBOR] / frames),
		static_cast<unsigned long>(g_pspProfilePassDraws[PSP_PASS_DISTANT] / frames), static_cast<unsigned long>(g_pspProfilePassTris[PSP_PASS_DISTANT] / frames),
		static_cast<unsigned long>(g_pspProfilePassDraws[PSP_PASS_ACTORS] / frames), static_cast<unsigned long>(g_pspProfilePassTris[PSP_PASS_ACTORS] / frames),
		static_cast<unsigned long>(g_pspProfilePassDraws[PSP_PASS_DOORS] / frames), static_cast<unsigned long>(g_pspProfilePassTris[PSP_PASS_DOORS] / frames),
		static_cast<unsigned long>(g_pspProfilePassDraws[PSP_PASS_DECALS] / frames), static_cast<unsigned long>(g_pspProfilePassTris[PSP_PASS_DECALS] / frames),
		static_cast<unsigned long>(g_pspProfilePassDraws[PSP_PASS_TRANSPARENT] / frames), static_cast<unsigned long>(g_pspProfilePassTris[PSP_PASS_TRANSPARENT] / frames));
	memset(g_pspProfilePassDraws, 0, sizeof(g_pspProfilePassDraws));
	memset(g_pspProfilePassTris, 0, sizeof(g_pspProfilePassTris));
	g_pspProfileTriangles = 0;
	g_pspProfileDrawCalls = 0;
	g_pspDrawListFlushes = 0;
	// (how hard the physics asked the collision grid: floors, rays and the triangles both of them looked at)
	logf("profile collision per frame: triangles %lu floors %d rays %d steps %d",
		static_cast<unsigned long>(g_collisionTrisVisited / frames),
		g_profCalls[PCALL_FLOORS] / static_cast<int>(frames), g_profCalls[PCALL_RAYS] / static_cast<int>(frames),
		g_profCalls[PCALL_STEPS] / static_cast<int>(frames));
	g_collisionTrisVisited = 0;
	for (int& c : g_profCalls)
		c = 0;
	// (where the run is: a scripted or manual check reads this back to see what the pad's steps did)
	const World& w = s_session.w;
	logf("profile state: t %.1f screen %d menu %d name %d dialogue %d cell %s grid %d,%d player=(%.2f,%.2f,%.2f) yaw=%.3f "
		"controls %d off %u paused %d move=(%.2f,%.2f) look=(%.2f,%.2f)",
		w.time, static_cast<int>(s_session.screen), s_session.menuOpen() ? 1 : 0, s_session.wantName ? 1 : 0,
		s_session.dlg.open ? 1 : 0,
		w.current >= 0 && static_cast<size_t>(w.current) < w.cells.size() ? w.cellName().c_str() : "none",
		w.current >= 0 && static_cast<size_t>(w.current) < w.cells.size() ? w.cells[w.current].gx : 0,
		w.current >= 0 && static_cast<size_t>(w.current) < w.cells.size() ? w.cells[w.current].gy : 0,
		w.player.feet[0], w.player.feet[1], w.player.feet[2], w.player.yaw,
		w.controlsEnabled ? 1 : 0, w.controlsOff, s_session.worldPaused() ? 1 : 0,
		s_dbgMoveX, s_dbgMoveY, s_dbgLookX, s_dbgLookY);
	logf("profile body: swim %d ground %d vz %.0f waterZ %.0f", w.player.swimming ? 1 : 0,
		w.player.onGround ? 1 : 0, (double)w.player.vz,
		w.current >= 0 && static_cast<size_t>(w.current) < w.cells.size()
			? (double)w.cells[w.current].live->cell.waterZ : 0.0);
	// (what pushed the body back this frame: a wall of the mesh, a shut door, a person. A walk that stops has its reason)
	if (g_playerBlock && *g_playerBlock)
		logf("profile block: %s (feet %.0f %.0f %.0f)", g_playerBlock, w.player.feet[0], w.player.feet[1], w.player.feet[2]);
	// (the opening's own scripts drive the ship: their states answer why the player is held still, and they change a
	// handful of times a session, so only a change is written)
	std::string hold;
	for (const ScriptInstance& inst : w.scripts)
	{
		if (inst.ref < 0 || !inst.script)
			continue;
		const std::string& name = inst.script->name;
		if (name.size() < 7 || lower(name).compare(0, 7, "chargen") != 0)
			continue;
		char entry[96];
		std::snprintf(entry, sizeof(entry), "%s@%s=%g", name.c_str(),
			inst.ref < static_cast<int>(w.refs.size()) ? w.refs[inst.ref].id.c_str() : "-",
			inst.locals.empty() ? -1.0f : inst.locals[0]);
		hold += hold.empty() ? entry : std::string(", ") + entry;
	}
	static std::string lastHold;
	if (hold != lastHold)
	{
		logf("profile scripts: %s", hold.c_str());
		lastHold = hold;
	}
	for (float& p : g_profParts)
		p = 0.0f;
	for (float& p : g_pspRenderProfile)
		p = 0.0f;
#endif
}

extern "C" int pspCellRuntimeWantsQuit(void)
{
	return (s_loaded && s_session.wantQuit) || s_titleQuit;
}

// What a scripted run's `goto` step steers by (source/psp/autoinput.c): only compiled into measurement builds
extern "C" int pspAutoInputPose(float* x, float* y, float* yaw)
{
	if (!s_loaded || !x || !y || !yaw)
		return 0;
	const World& w = s_session.w;
	*x = w.player.feet[0];
	*y = w.player.feet[1];
	*yaw = w.player.yaw;
	return 1;
}

extern "C" int pspAutoInputTarget(const char* id, float* x, float* y)
{
	if (!s_loaded || !id || !*id || !x || !y)
		return 0;
	World& w = s_session.w;
	const int ref = w.findRefAnywhere(id);
	if (ref < 0 || static_cast<size_t>(ref) >= w.refs.size())
		return 0;
	*x = w.refs[ref].pos[0];
	*y = w.refs[ref].pos[1];
	return 1;
}

extern "C" int pspAutoInputTalk(const char* id)
{
	if (!s_loaded || !id || !*id)
		return 0;
	World& w = s_session.w;
	const int ref = w.findRefAnywhere(id);
	if (ref < 0)
	{
		logf("autoinput: talk to %s: no such reference", id);
		return 0;
	}
	s_session.playerActivate(ref);
	return 1;
}

extern "C" int pspAutoInputTopic(const char* topic)
{
	if (!s_loaded || !topic || !*topic)
		return 0;
	if (!s_session.dlg.open)
	{
		logf("autoinput: topic %s: no dialogue open", topic);
		return 0;
	}
	const size_t history = s_session.dlg.history.size();
	dialogueTopic(s_session.dlg, s_session.w, s_session, topic);
	const bool responded = s_session.dlg.history.size() != history;
	logf("autoinput: topic %s -> %s (history %zu, journal %zu, gold %d)",
		topic, responded ? "response" : "no response", s_session.dlg.history.size(),
		s_session.w.journal.size(), s_session.w.itemCount("gold_001"));
	return responded ? 1 : 0;
}

extern "C" int pspAutoInputJournal(const char* quest)
{
	if (!s_loaded || !quest || !*quest)
		return 0;
	const int stage = s_session.w.getJournal(quest);
	const bool finished = s_session.w.questFinished.count(lower(quest)) != 0;
	logf("autoinput: journal %s = %d%s", quest, stage, finished ? " (finished)" : "");
	return stage;
}

extern "C" int pspAutoInputPersuade(int kind)
{
	if (!s_loaded)
		return 0;
	if (!s_session.dlg.open)
	{
		logf("autoinput: persuade %d: no dialogue open", kind);
		return 0;
	}
	s_session.persuade(kind);
	logf("autoinput: persuade %d -> disposition %d", kind, s_session.w.refs[s_session.dlg.ref].disposition);
	return 1;
}

extern "C" int pspAutoInputEquip(const char* id)
{
	if (!s_loaded || !id || !*id)
		return 0;
	const std::string want = lower(id);
	for (size_t k = 0; k < s_session.w.inventory.size(); ++k)
		if (lower(s_session.w.inventory[k].id) == want)
		{
			const bool ok = s_session.equipItem(static_cast<int>(k), true);
			logf("autoinput: equip %s -> inventory %zu (%s)", id, k, ok ? "ok" : "refused");
			return ok ? 1 : 0;
		}
	logf("autoinput: equip %s: not carried", id);
	return 0;
}

extern "C" int pspAutoInputGlobal(const char* name)
{
	if (!s_loaded || !name || !*name)
		return 0;
	const std::string key = lower(name);
	auto it = s_session.w.globals.find(key);
	const float value = it != s_session.w.globals.end() ? it->second : 0.0f;
	logf("autoinput: global %s = %g", name, (double)value);
	return static_cast<int>(value);
}

extern "C" int pspAutoInputSetJournal(const char* quest, int index)
{
	if (!s_loaded || !quest || !*quest)
		return 0;
	s_session.w.setJournal(quest, index);
	logf("autoinput: setjournal %s = %d", quest, index);
	return 1;
}

extern "C" int pspAutoInputChoice(int value)
{
	if (!s_loaded)
		return 0;
	if (!s_session.dlg.open)
	{
		logf("autoinput: choice value %d: no dialogue open", value);
		return 0;
	}
	for (const auto& choice : s_session.dlg.choices)
		if (choice.second == value)
		{
			logf("autoinput: choice value %d (%s)", value, choice.first.c_str());
			dialogueChoose(s_session.dlg, s_session.w, s_session, choice.second);
			return 1;
		}
	logf("autoinput: choice value %d not offered (%d choices)", value, static_cast<int>(s_session.dlg.choices.size()));
	return 0;
}

extern "C" int pspCellRuntimeDraw(void)
{
	if (!s_loaded)
	{
		if (s_titleScreen == PSP_TITLE_LOAD)
			pspDrawTitleLoad();
		else if (s_titleScreen == PSP_TITLE_OPTIONS)
			drawPspOptions();
		else if (s_titleScreen == PSP_TITLE_CREDITS)
			pspDrawTitleCredits();
		else
		{
			pspDrawTitleMenu();
			if (s_titleScreen == PSP_TITLE_CONFIRM)
				pspDrawConfirm();
		}
		return 1;
	}
	World& world = s_session.w;
	static bool rendererDiagnosticLogged;
	s_camera.pos[0] = world.player.feet[0];
	s_camera.pos[1] = world.player.feet[1];
	s_camera.pos[2] = playerEyeZ(world.player);
	s_camera.yaw = world.player.yaw;
	s_camera.pitch = world.player.pitch;
	s_session.viewCamera(s_camera);
	PlayerBody* preview = s_session.screen == SCR_RACE ? &s_session.body : nullptr;
	// (the name entry covers the whole screen: the cell behind it would be work no one sees, and the panel's own clear
	// colour is opaque)
	int draws = 0;
	if (!s_session.wantName)
	{
		// Seen through a werewolf's eyes in first person, the world's vertical FOV widens (OpenMW's
		// General_Werewolf_FOV / engine.cpp g_worldFovY); the first-person arms keep their own FOV.
		float worldFov = 60.0f;
		if (world.stats.werewolf && !s_session.thirdPerson && !s_session.previewFace)
		{
			const float wolfFov = world.game.firstPerson.werewolfFov;
			if (wolfFov > 1.0f && wolfFov < 179.0f)
				worldFov = wolfFov;
		}
		// (the inherited 5-unit near plane: a larger one clipped walls/clutter the camera can approach and cut
		// through nearby textures; the PSP depth buffer is 16 bits)
		draws = pspRenderCellBatches(world.here(), s_camera, worldFov, 5.0f, 7168.0f, &world, preview, &s_session);
		if (draws >= 0 && !s_session.thirdPerson && !s_session.previewFace)
		{
#if MWPSP_NO_VIEWMODEL
			const int viewModelDraws = 0;
#else
			const int viewModelDraws = pspRenderViewModel(s_session.vm, world, s_camera);
#endif
			if (viewModelDraws < 0)
				draws = -1;
		}
	}
	if (!rendererDiagnosticLogged)
	{
		logf("psp renderer diagnostic: current=%d cell=%s batches=%lu shared=%lu places=%lu draws=%d player=(%.2f,%.2f,%.2f) yaw=%.3f pitch=%.3f",
			world.current, s_startCell.c_str(), static_cast<unsigned long>(world.here().batches.size()),
			static_cast<unsigned long>(world.here().shared.size()), static_cast<unsigned long>(world.here().places.size()), draws,
			world.player.feet[0], world.player.feet[1], world.player.feet[2], world.player.yaw, world.player.pitch);
		rendererDiagnosticLogged = true;
	}
	if (draws >= 0)
	{
		pspBegin2d();
		if (s_session.wantName)
			drawPspNameEntry();
		else if (!s_session.messages.empty())
			drawPspMessage(s_session);
		else if (s_session.screen == SCR_CLASS_CREATE)
			drawPspClassCreate(s_session);
		else if (pspChargenScreen(s_session.screen))
			drawPspChargen(s_session);
		else if (s_session.screen == SCR_DIALOGUE && s_session.dlg.open)
			drawPspDialogue(s_session);
		else if (s_session.screen == SCR_TRAVEL)
			drawPspTravel(s_session);
		else if (s_session.screen == SCR_BARTER)
			drawPspBarter(s_session);
		else if (s_session.screen == SCR_PERSUADE)
			drawPspPersuade(s_session);
		else if (s_session.screen == SCR_TRAINING)
			drawPspTraining(s_session);
		else if (s_session.screen == SCR_ENCHANT)
			drawPspEnchant(s_session);
		else if (s_session.screen == SCR_SPELLMAKE)
			drawPspSpellmake(s_session);
		else if (s_session.screen == SCR_REPAIR)
			drawPspRepair(s_session);
		else if (s_session.screen == SCR_SPELLS)
			drawPspSpellShop(s_session);
		else if (s_session.screen == SCR_CONTAINER)
			drawPspContainer(s_session);
		else if (s_session.screen == SCR_INVENTORY)
			drawPspInventory(s_session);
		else if (s_session.screen == SCR_RECHARGE)
			drawPspRecharge(s_session);
		else if (s_session.screen == SCR_ALCHEMY)
			drawPspAlchemy(s_session);
		else if (s_session.screen == SCR_BOOK)
			drawPspBook(s_session);
		else if (s_session.screen == SCR_JOURNAL)
			drawPspJournal(s_session);
		else if (s_session.screen == SCR_MAGIC)
			drawPspMagic();
		else if (s_session.screen == SCR_MAP)
			drawPspMap();
		else if (s_session.screen == SCR_STATS)
			drawPspStats();
		else if (s_session.screen == SCR_OPTIONS)
			drawPspOptions();
		else if (s_session.screen == SCR_ARREST)
			drawPspArrest();
		else if (s_session.screen == SCR_DEATH)
			drawPspDeath();
		else if (s_session.screen == SCR_END)
			drawPspEnd();
		else if (s_session.screen == SCR_REST)
			drawPspRest();
		else if (s_session.screen == SCR_LEVELUP)
		{
#if defined(MWPSP_PROFILE)
			logf("levelup: screen branch");
#endif
			drawPspLevelUp();
		}
		else if (s_session.screen == SCR_GAMEMENU)
			drawPspMenu();
		else if (!pspScreenImplemented(s_session.screen))
			drawPspUnsupportedScreen(s_session.screen);
		else
		{
			drawPspHud(world);
			drawPspQuickKeyOverview(world);
		}
	}
	return draws;
}

// Called by main.c after each frame's GE sync: pending GPU-freed linear blocks (race-piece changes, texture frees)
// can now be returned to the heap instead of accumulating until the next cell load.
extern "C" void pspCellRuntimeRetire(void)
{
	linearRetire();
}

// Called by main.c once per frame after measuring update/draw/GE: drives the inherited adaptive view distance
// (Session::adaptView) and particle budget, which the 3DS engine loop calls but the PSP loop had omitted.
extern "C" void pspCellRuntimeAdaptView(float workMs, float frameMs)
{
	if (s_loaded)
		s_session.adaptView(workMs, frameMs);
}

extern "C" void pspCellRuntimeShutdown(void)
{
	pspResetMinimapCache();
	pspFreeMenuTexture();
	pspFreeMenuOver();
	pspFreeTitleLogo();
	pspFreeLoadingSplash();
	pspFreeHudTextures();
	pspFreeUiFont();
	pspFreeUiAtlas();
	pspFreeIconPages();
	if (s_loaded)
		s_session.shutdown();
	s_loaded = false;
	if (s_runtimeInitialized)
	{
		audioExit();
		pspRendererFreeWaterFrames();
		pspRendererFreeCausticFrames();
		pspRendererFreeWeatherTextures();
		pspRendererFreeSkyTextures();
		distantFree();
		pspFreeWorldMapTextures();
		linearRetire();
		s_runtimeInitialized = false;
	}
}
