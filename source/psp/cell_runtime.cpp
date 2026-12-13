#include "psp/cell_renderer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <new>

#include "mwrender/animation.hpp"
#include "mwrender/npcanimation.hpp"
#include "mwrender/objectpaging.hpp"
#include "mwrender/objects.hpp"
#include "mwworld/player.hpp"
#include "mwworld/worldimp.hpp"
#include "mwbase/session.hpp"
#include "mwbase/sessionhelpers.hpp"
#include "mwmechanics/npcstats.hpp"
#include "mwmechanics/enchantinghelpers.hpp"
#include "mwmechanics/alchemyhelpers.hpp"
#include "mwdialogue/dialoguemanagerimp.hpp"
#include "mwgui/savegamedialog.hpp"
#include "mwgui/windowmanagerimp.hpp"
#include "mwsound/soundmanagerimp.hpp"
#include "components/debug/log.hpp"
#include "components/debug/profile.hpp"
#include "psp/input_game.h"
#include "psp/gu_list.h"
#include "psp/log.h"
#include "psp/render_profile.hpp"
#include "platform/linear.hpp"
#include "platform/cellarena.hpp"
#include "platform/console.hpp"
#include "platform/render_types.hpp"
#include "platform/asset_manifest.hpp"
#include "platform/audio_psp.hpp"

#include "platform/psp_memory.h"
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
int s_magicFocus;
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
bool pspInteriorMapBounds(const Cell& cell, float minXY[2], float& size);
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
std::string s_journalText;
std::string s_journalTitle;
std::vector<std::string> s_journalLines;
std::vector<SaveInfo> s_saveChoices;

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

void uiText(const char* text, float x, float y, unsigned int color)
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

void drawPspMenu()
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
	uiRect(58.0f, 30.0f, 364.0f, 222.0f, GU_RGBA(37, 30, 22, 255));
	uiRect(58.0f, 38.0f, 364.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	if (s_menuMode == 1 || s_menuMode == 2)
	{
		uiText(s_menuMode == 2 ? "CHOOSE SAVE" : "LOAD GAME", 84.0f, 50.0f, GU_RGBA(239, 211, 157, 255));
		if (s_saveChoices.empty())
			uiText("NO SAVES", 88.0f, 94.0f, GU_RGBA(205, 184, 145, 255));
		else
		{
			const int first = std::max(0, s_saveFocus - 4);
			const int last = std::min(static_cast<int>(s_saveChoices.size()), first + 5);
			for (int i = first; i < last; ++i)
			{
				const float y = 83.0f + (i - first) * 29.0f;
				if (i == s_saveFocus)
					uiRect(76.0f, y - 4.0f, 326.0f, 25.0f, GU_RGBA(77, 59, 34, 255));
				std::string title = s_saveChoices[i].title.empty() ? "SAVE SLOT" : s_saveChoices[i].title;
				for (char& ch : title)
				{
					const unsigned char c = static_cast<unsigned char>(ch);
					ch = std::isalnum(c) ? static_cast<char>(std::toupper(c)) : ' ';
				}
				uiText(title.c_str(), 88.0f, y, i == s_saveFocus
					? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
			}
		}
		uiText("CROSS LOAD", 88.0f, 229.0f, GU_RGBA(205, 184, 145, 255));
		uiText("CIRCLE BACK", 270.0f, 229.0f, GU_RGBA(205, 184, 145, 255));
	}
	else
	{
		uiText("GAME MENU", 84.0f, 50.0f, GU_RGBA(239, 211, 157, 255));
		static const char* const labels[] = { "RETURN TO GAME", "REST / WAIT", "SAVE GAME", "SAVE AS", "LOAD GAME", "MAGIC", "CHARACTER STATS", "WORLD / LOCAL MAP", "JOURNAL", "OPTIONS", "SAVE AND QUIT" };
		for (int i = 0; i < 11; ++i)
		{
			const float y = 60.0f + i * 15.0f;
			if (i == s_menuFocus)
				uiRect(76.0f, y - 2.0f, 326.0f, 13.0f, GU_RGBA(77, 59, 34, 255));
			uiText(labels[i], 88.0f, y, i == s_menuFocus
				? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		}
		if (s_menuNotice)
			uiText("SAVE FAILED", 270.0f, 50.0f, GU_RGBA(232, 104, 84, 255));
		uiText("CROSS SELECT", 88.0f, 231.0f, GU_RGBA(205, 184, 145, 255));
		uiText("CIRCLE BACK", 270.0f, 231.0f, GU_RGBA(205, 184, 145, 255));
	}
	sceGuEnable(GU_DEPTH_TEST);
}

int pspOptionRows(int tab)
{
	static const int counts[] = { 5, 2, 3 };
	return counts[std::max(0, std::min(2, tab))];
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
		g_lookSpeed = kLookDefaultPct;
		g_stickZonePct = kStickZoneDefaultPct;
		g_invertY = false;
		break;
	}
	pspInputSetDeadZone(g_stickZonePct / 100.0f);
	audioSetScales(session.effectsVolume / 100.0f, session.musicVolume / 100.0f);
	session.saveSettings();
}

void drawPspOptions()
{
	static const char* const tabs[] = { "GAMEPLAY", "AUDIO", "CONTROLS" };
	static const char* const labels[3][5] = {
		{ "DIFFICULTY", "COMBAT HITS", "HIT NUMBERS", "USE BEST ATTACK", "SUBTITLES" },
		{ "EFFECTS VOLUME", "MUSIC VOLUME", "", "", "" },
		{ "LOOK SENSITIVITY", "ANALOG DEAD ZONE", "INVERT LOOK", "", "" }
	};
	char value[40];
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
	uiRect(58.0f, 30.0f, 364.0f, 222.0f, GU_RGBA(37, 30, 22, 255));
	uiRect(66.0f, 58.0f, 348.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("OPTIONS", 78.0f, 39.0f, GU_RGBA(239, 211, 157, 255));
	for (int tab = 0; tab < 3; ++tab)
	{
		const float x = 78.0f + tab * 112.0f;
		if (tab == s_optionsTab)
			uiRect(x - 4.0f, 68.0f, 98.0f, 22.0f, GU_RGBA(77, 59, 34, 255));
		uiText(tabs[tab], x, 72.0f, tab == s_optionsTab
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	for (int row = 0; row < pspOptionRows(s_optionsTab); ++row)
	{
		const float y = 104.0f + row * 24.0f;
		if (row == s_optionsFocus)
			uiRect(72.0f, y - 3.0f, 336.0f, 20.0f, GU_RGBA(77, 59, 34, 255));
		uiText(labels[s_optionsTab][row], 82.0f, y, row == s_optionsFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		switch (s_optionsTab)
		{
		case 0:
			switch (row)
			{
			case 0: std::snprintf(value, sizeof(value), "%d", s_session.difficulty); break;
			case 1: std::snprintf(value, sizeof(value), "%s", s_session.combatMode == Session::COMBAT_GBAC ? "GLANCING + CRITS" : "VANILLA"); break;
			case 2: std::snprintf(value, sizeof(value), "%s", s_session.hitIndicators ? "ON" : "OFF"); break;
			case 3: std::snprintf(value, sizeof(value), "%s", s_session.bestAttack ? "ON" : "OFF"); break;
			default: std::snprintf(value, sizeof(value), "%s", g_subtitles ? "ON" : "OFF"); break;
			}
			break;
		case 1:
			std::snprintf(value, sizeof(value), "%d%%", row == 0 ? s_session.effectsVolume : s_session.musicVolume);
			break;
		default:
			switch (row)
			{
			case 0: std::snprintf(value, sizeof(value), "%d%%", g_lookSpeed); break;
			case 1: std::snprintf(value, sizeof(value), "%d%%", g_stickZonePct); break;
			default: std::snprintf(value, sizeof(value), "%s", g_invertY ? "ON" : "OFF"); break;
			}
			break;
		}
		uiText(value, 286.0f, y, GU_RGBA(239, 211, 157, 255));
	}
	uiText("L/R PAGE  UP/DOWN SELECT  LEFT/RIGHT CHANGE", 70.0f, 225.0f, GU_RGBA(205, 184, 145, 255));
	uiText("SQUARE DEFAULTS  CIRCLE BACK", 112.0f, 240.0f, GU_RGBA(205, 184, 145, 255));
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
	uiRect(42.0f, 50.0f, 396.0f, 172.0f, GU_RGBA(18, 15, 12, 240));
	uiRect(50.0f, 58.0f, 380.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("GUARD", 66.0f, 70.0f, GU_RGBA(239, 211, 157, 255));
	char message[128];
	std::snprintf(message, sizeof(message), "STOP RIGHT THERE. YOUR BOUNTY IS %d GOLD.", s_session.w.bounty);
	uiText(message, 66.0f, 97.0f, GU_RGBA(255, 242, 211, 255));
	uiText("PAY THE COURT, SERVE YOUR SENTENCE, OR RESIST.", 66.0f, 116.0f, GU_RGBA(205, 184, 145, 255));
	for (int i = 0; i < count; ++i)
	{
		const int choice = canPay ? i : i + 1;
		const float y = 145.0f + i * 22.0f;
		if (i == s_arrestFocus)
			uiRect(62.0f, y - 3.0f, 356.0f, 18.0f, GU_RGBA(77, 59, 34, 255));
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
	uiText("UP/DOWN CHOOSE  CROSS CONFIRM", 92.0f, 202.0f, GU_RGBA(205, 184, 145, 255));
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
	uiRect(48.0f, 50.0f, 384.0f, 170.0f, GU_RGBA(18, 15, 12, 240));
	uiRect(56.0f, 58.0f, 368.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("YOU HAVE DIED", 72.0f, 72.0f, GU_RGBA(239, 211, 157, 255));
	uiText(s_session.deathAnySave ? "LOAD A SAVE TO CONTINUE." : "THERE ARE NO SAVES TO LOAD.",
		72.0f, 99.0f, GU_RGBA(205, 184, 145, 255));
	for (int i = 0; i < count; ++i)
	{
		const int choice = !s_session.deathSave.empty() ? i : (s_session.deathAnySave ? 1 : 2);
		const char* label = choice == 0 ? "LOAD LAST SAVE" : choice == 1 ? "CHOOSE A SAVE" : "START A NEW GAME";
		const float y = 139.0f + i * 26.0f;
		if (i == s_deathFocus)
			uiRect(64.0f, y - 3.0f, 352.0f, 20.0f, GU_RGBA(77, 59, 34, 255));
		uiText(label, 76.0f, y, i == s_deathFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	uiText("UP/DOWN CHOOSE  CROSS CONFIRM", 98.0f, 190.0f, GU_RGBA(205, 184, 145, 255));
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
	uiRect(50.0f, 46.0f, 380.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("RELEASED", 66.0f, 58.0f, GU_RGBA(239, 211, 157, 255));
	uiText("YOU ARE FREE TO CONTINUE EXPLORING VvARDENFELL.", 66.0f, 92.0f, GU_RGBA(255, 242, 211, 255));
	uiText("CROSS CONTINUE", 174.0f, 184.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspStats()
{
	const PlayerStats& stats = s_session.w.stats;
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
	uiRect(34.0f, 24.0f, 412.0f, 224.0f, GU_RGBA(37, 30, 22, 255));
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
			std::snprintf(line, sizeof(line), "%s %d", attrName(s_session.w, i).c_str(), stats.attributes[i]);
			uiText(line, (i & 1) ? 258.0f : 54.0f, 143.0f + (i / 2) * 21.0f,
				GU_RGBA(205, 184, 145, 255));
		}
	}
	else
	{
		const int first = (s_statsPage - 1) * 9;
		const int last = std::min(first + 9, 27);
		std::snprintf(line, sizeof(line), "SKILLS %d/3  LEVEL %d", s_statsPage, stats.level);
		uiText(line, 54.0f, 57.0f, GU_RGBA(255, 242, 211, 255));
		for (int i = first; i < last; ++i)
		{
			const float need = s_session.skillNeed(i);
			const int progress = stats.skills[i] >= 100 || need <= 0.0f ? 100
				: std::max(0, std::min(99, static_cast<int>(100.0f * stats.skillProgress[i] / need)));
			std::snprintf(line, sizeof(line), "%-17.17s %3d %2d%%", skillName(s_session.w, i).c_str(),
				stats.skills[i], progress);
			uiText(line, 54.0f, 77.0f + (i - first) * 17.0f, GU_RGBA(205, 184, 145, 255));
		}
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
	uiRect(34.0f, 24.0f, 412.0f, 224.0f, GU_RGBA(37, 30, 22, 255));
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
		s_magicFocus = std::max(0, std::min(s_magicFocus, count - 1));
		const int first = std::max(0, std::min(s_magicFocus - 4, count - 9));
		const int last = std::min(count, first + 9);
		for (int i = first; i < last; ++i)
		{
			const float y = 61.0f + (i - first) * 18.0f;
			if (i == s_magicFocus)
				uiRect(48.0f, y - 2.0f, 384.0f, 17.0f, GU_RGBA(77, 59, 34, 255));
			const std::string& id = choices[i];
			const bool item = id.compare(0, 5, "item:") == 0;
			const std::string key = item ? id.substr(5) : id;
			std::string name = item
				? (s_session.w.game.object(key) ? s_session.w.game.object(key)->name.str() : key)
				: (s_session.w.game.spells.count(key) ? s_session.w.game.spells.at(key).name : key);
			if (id == s_session.w.stats.selectedSpell)
				name = "* " + name;
			uiText(name.c_str(), 58.0f, y, i == s_magicFocus
				? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		}
		const std::string& selected = choices[s_magicFocus];
		if (selected.compare(0, 5, "item:") == 0)
			uiText("ENCHANTED ITEM", 54.0f, 226.0f, GU_RGBA(205, 184, 145, 255));
		else
		{
			auto spell = s_session.w.game.spells.find(selected);
			if (spell != s_session.w.game.spells.end())
			{
				if (spell->second.type == 5)
					uiText("POWER  ONCE PER DAY", 54.0f, 226.0f, GU_RGBA(205, 184, 145, 255));
				else
				{
					std::snprintf(line, sizeof(line), "COST %d MP   CHANCE %d%%", spell->second.cost,
						s_session.castChance(spell->second));
					uiText(line, 54.0f, 226.0f, GU_RGBA(205, 184, 145, 255));
				}
			}
		}
	}
	uiText("L+DPAD SET QUICKKEY", 54.0f, 245.0f, GU_RGBA(205, 184, 145, 255));
	uiText("X READY O BACK", 310.0f, 245.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspMapArrow(float x, float y, float yaw)
{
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
	sceGuTexMode(texture.format, 0, 0, GU_FALSE);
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
		uiText("DPAD PAN L/R ZOOM TRI CENTER", 34.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
		uiText("SQUARE LOCAL MAP", 34.0f, 254.0f, GU_RGBA(205, 184, 145, 255));
		uiText("O BACK", 400.0f, 254.0f, GU_RGBA(205, 184, 145, 255));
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
			if (found != world.mapFog.end() && found->second.size() == World::kMapFog * World::kMapFog)
			{
				sceGuEnable(GU_BLEND);
				sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
				const int n = World::kMapFog;
				const float tile = size / n;
				const float tw = tile / s_mapExtent * 480.0f;
				const float th = tile / mapHeight * 272.0f;
				for (int j = 0; j < n; ++j)
					for (int i = 0; i < n; ++i)
					{
						const unsigned char level = found->second[j * n + i];
						if (!level)
							continue;
						const float wx = minXY[0] + (i + 0.5f) * tile;
						const float wy = minXY[1] + size - (j + 0.5f) * tile;
						const float sx = 240.0f + (wx - s_mapCenterX) / s_mapExtent * 480.0f;
						const float sy = 136.0f - (wy - s_mapCenterY) / mapHeight * 272.0f;
						const unsigned int alpha = std::min(255u, static_cast<unsigned int>(level) * 17u);
						uiRect(sx - tw * 0.5f, sy - th * 0.5f, tw + 1.0f, th + 1.0f,
							GU_RGBA(0, 0, 0, alpha));
					}
				sceGuDisable(GU_BLEND);
			}
		}
	}
	drawPspMapArrow(px, py, world.player.yaw);
	uiRect(0.0f, 0.0f, 480.0f, 42.0f, GU_RGBA(20, 16, 12, 225));
	uiRect(0.0f, 232.0f, 480.0f, 40.0f, GU_RGBA(20, 16, 12, 225));
	uiText(interior ? "LOCAL INTERIOR MAP" : "LOCAL EXTERIOR MAP", 34.0f, 15.0f,
		GU_RGBA(239, 211, 157, 255));
	uiText("DPAD PAN L/R ZOOM TRI CENTER", 34.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
	uiText(world.game.map.file.empty() ? "O BACK" : "SQUARE WORLD MAP", 34.0f, 254.0f,
		GU_RGBA(205, 184, 145, 255));
	if (!world.game.map.file.empty())
		uiText("O BACK", 400.0f, 254.0f, GU_RGBA(205, 184, 145, 255));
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
	uiRect(44.0f, 30.0f, 392.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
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
		uiText("LEFT/RIGHT HOURS   CROSS SELECT   CIRCLE BACK", 68.0f, 231.0f, GU_RGBA(205,184,145,255));
	}
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspLevelUp()
{
	static const char* const names[] = { "STRENGTH", "INTELLIGENCE", "WILLPOWER", "AGILITY", "SPEED", "ENDURANCE", "PERSONALITY", "LUCK" };
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18,15,12,255));
	uiRect(48.0f, 20.0f, 384.0f, 232.0f, GU_RGBA(37,30,22,255));
	uiText("LEVEL UP - CHOOSE ATTRIBUTES", 68.0f, 36.0f, GU_RGBA(239,211,157,255));
	for (int i = 0; i < 8; ++i)
	{
		const float x = 68.0f + (i / 4) * 178.0f, y = 70.0f + (i % 4) * 30.0f;
		const bool selected = std::find(s_session.levelPicks.begin(), s_session.levelPicks.end(), i) != s_session.levelPicks.end();
		if (i == s_session.levelCursor)
			uiRect(x - 4.0f, y - 3.0f, 168.0f, 24.0f, GU_RGBA(77,59,34,255));
		char label[48];
		std::snprintf(label, sizeof(label), "%c %s %d +%d", selected ? '+' : ' ', names[i],
			s_session.w.stats.attributes[i], s_session.attrMultiplier(i));
		uiText(label, x, y, s_session.w.stats.attributes[i] >= 100 ? GU_RGBA(110,100,82,255) : GU_RGBA(255,242,211,255));
	}
	if (s_session.levelCursor == 8)
		uiRect(183.0f, 201.0f, 112.0f, 24.0f, GU_RGBA(77,59,34,255));
	uiText("OK", 222.0f, 207.0f, GU_RGBA(255,242,211,255));
	uiText("CROSS SELECT   UP/DOWN MOVE   LEFT/RIGHT COLUMN", 68.0f, 234.0f, GU_RGBA(205,184,145,255));
	sceGuEnable(GU_DEPTH_TEST);
}

void drawPspNameEntry()
{
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
	uiRect(52.0f, 16.0f, 376.0f, 238.0f, GU_RGBA(37, 30, 22, 255));
	uiRect(52.0f, 16.0f, 376.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	const char* prompt = s_session.wantText == Session::TEXT_SEARCH ? "JOURNAL SEARCH" : "WHAT IS YOUR NAME";
	uiText(prompt, 78.0f, 32.0f, GU_RGBA(239, 211, 157, 255));
	uiRect(78.0f, 54.0f, 324.0f, 22.0f, GU_RGBA(12, 10, 8, 255));
	const std::string shownName = s_nameBuffer.empty() ? "_" : s_nameBuffer;
	uiText(shownName.c_str(), 86.0f, 58.0f, GU_RGBA(255, 242, 211, 255));
	const unsigned int labelColor = GU_RGBA(205, 184, 145, 255);
	const unsigned int selectedColor = GU_RGBA(255, 242, 211, 255);
	// (the twenty-six letters in six columns; space, delete and done as their own wide buttons beneath them)
	for (int i = 0; i < 29; ++i)
	{
		if (i < 26)
		{
			const int row = i / 6, column = i % 6;
			const float x = 78.0f + column * 53.0f;
			const float y = 86.0f + row * 27.0f;
			uiRect(x, y, 49.0f, 23.0f, i == s_nameCursor ? GU_RGBA(77, 59, 34, 255) : GU_RGBA(26, 22, 17, 255));
			const char label[2] = { static_cast<char>('A' + i), 0 };
			uiText(label, x + 19.0f, y + 4.0f, i == s_nameCursor ? selectedColor : labelColor);
			continue;
		}
		const float x = 78.0f + (i - 26) * 110.0f;
		const float y = 221.0f;
		uiRect(x, y, 104.0f, 23.0f, i == s_nameCursor ? GU_RGBA(77, 59, 34, 255) : GU_RGBA(26, 22, 17, 255));
		const char* label = i == 26 ? "SPACE" : i == 27 ? "DELETE" : "DONE";
		uiText(label, x + 52.0f - static_cast<float>(std::strlen(label)) * 6.0f, y + 4.0f,
			i == s_nameCursor ? selectedColor : labelColor);
	}
	uiText("CROSS SELECT   START DONE", 78.0f, 256.0f, labelColor);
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

std::vector<std::string> pspUiLines(const std::string& value)
{
	std::vector<std::string> lines(1);
	for (size_t i = 0; i < value.size(); ++i)
	{
		const char c = value[i];
		if (c == '\n')
		{
			if (lines.size() < 2)
				lines.emplace_back();
			continue;
		}
		if (lines.back().size() == 28)
		{
			if (lines.size() == 2)
				break;
			lines.emplace_back();
		}
		lines.back().push_back(c);
	}
	return lines;
}

std::vector<std::string> pspChargenRows(const Session& session)
{
	std::vector<std::string> rows;
	switch (session.screen)
	{
	case SCR_RACE:
		if (s_raceMode == 0)
		{
			for (const RaceDef& race : session.w.game.races)
				if (race.playable)
					rows.push_back(race.name);
		}
		else if (s_raceMode == 1 || s_raceMode == 2)
		{
			const auto* choices = playerHeadChoices(session.w, s_raceMode == 2);
			if (choices)
				for (const auto& choice : *choices)
					rows.push_back(choice.first.str());
			if (rows.empty())
				rows.push_back("NO OPTIONS AVAILABLE");
		}
		else
			rows.push_back("CONTINUE CHARACTER CREATION");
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
	case SCR_RACE:
		return s_raceMode == 0 ? "CHOOSE RACE" : s_raceMode == 1 ? "CHOOSE FACE"
			: s_raceMode == 2 ? "CHOOSE HAIR" : "RACE APPEARANCE SET";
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

void drawPspChargen(Session& session)
{
	resetChargenFocus(session);
	const std::vector<std::string> rows = pspChargenRows(session);
	const bool racePreview = session.screen == SCR_RACE;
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
	else
	{
		uiRect(0.0f, 0.0f, 480.0f, 272.0f, GU_RGBA(18, 15, 12, 255));
		uiRect(46.0f, 24.0f, 388.0f, 224.0f, GU_RGBA(37, 30, 22, 255));
		uiRect(46.0f, 24.0f, 388.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	}
	const char* title = pspChargenTitle(session);
	if (racePreview && s_raceMode == 3) title = "CONTINUE";
	uiText(title, racePreview ? 28.0f : 70.0f, 43.0f, GU_RGBA(239, 211, 157, 255));
	if (session.screen == SCR_RACE)
		uiText(session.w.stats.female ? "FEMALE" : "MALE", 28.0f, 58.0f, GU_RGBA(205, 184, 145, 255));
	const int visibleRows = racePreview ? 5 : 6;
	const int first = std::max(0, s_chargenFocus - visibleRows / 2);
	const int last = std::min(static_cast<int>(rows.size()), first + visibleRows);
	for (int i = first; i < last; ++i)
	{
		const bool quiz = session.screen == SCR_CLASS_QUIZ;
		const float y = (quiz ? 108.0f : racePreview ? 76.0f : 78.0f) + (i - first) * (quiz ? 42.0f : 25.0f);
		if (i == s_chargenFocus)
			uiRect(racePreview ? 24.0f : 66.0f, y - 3.0f, racePreview ? 174.0f : 348.0f,
				quiz ? 38.0f : 22.0f, GU_RGBA(77, 59, 34, 255));
		const unsigned int rowColor = i == s_chargenFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255);
		if (quiz)
		{
			const std::vector<std::string> lines = pspUiLines(rows[i]);
			for (size_t line = 0; line < lines.size(); ++line)
				uiText(lines[line].c_str(), racePreview ? 32.0f : 78.0f, y + line * 12.0f, rowColor);
		}
		else
			uiText(rows[i].c_str(), racePreview ? 32.0f : 78.0f, y, rowColor);
	}
	if (session.screen == SCR_CLASS_QUIZ && session.quizIndex >= 0
		&& session.quizIndex < static_cast<int>(session.w.game.quiz.size()))
	{
		char questionNumber[24];
		snprintf(questionNumber, sizeof(questionNumber), "QUESTION %d", session.quizIndex + 1);
		uiText(questionNumber, 70.0f, 59.0f, GU_RGBA(205, 184, 145, 255));
		const std::vector<std::string> lines = pspUiLines(session.w.game.quiz[session.quizIndex].question);
		for (size_t line = 0; line < lines.size(); ++line)
			uiText(lines[line].c_str(), 70.0f, 78.0f + line * 12.0f, GU_RGBA(239, 211, 157, 255));
	}
	if (session.screen == SCR_CLASS_RESULT)
	{
		uiText(session.pickedClass.c_str(), 78.0f, 68.0f, GU_RGBA(239, 211, 157, 255));
		uiText("BASED ON YOUR ANSWERS", 78.0f, 91.0f, GU_RGBA(205, 184, 145, 255));
	}
	if (session.screen == SCR_REVIEW)
	{
		uiText(session.w.stats.name.c_str(), 78.0f, 92.0f, GU_RGBA(239, 211, 157, 255));
		uiText("CHECK YOUR NAME THEN CONFIRM", 78.0f, 122.0f, GU_RGBA(205, 184, 145, 255));
	}
	if (session.screen == SCR_RACE)
	{
		uiText("CROSS SELECT", 25.0f, 207.0f, GU_RGBA(205, 184, 145, 255));
		uiText("LEFT/RIGHT TURN", 25.0f, 221.0f, GU_RGBA(205, 184, 145, 255));
		uiText("S BACK  L/R SEX", 25.0f, 235.0f, GU_RGBA(205, 184, 145, 255));
	}
	else
		uiText("CROSS SELECT", 78.0f, 229.0f, GU_RGBA(205, 184, 145, 255));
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
		for (int i = 0; i < 29; ++i)
		{
			const int row = i / 6, column = i % 6;
			const float x = 44.0f + column * 65.0f, y = 105.0f + row * 23.0f;
			uiRect(x, y, 60.0f, 20.0f, i == s_classKeyboardCursor ? GU_RGBA(77,59,34,255) : GU_RGBA(26,22,17,255));
			char label[8] = {};
			if (i < 26) label[0] = static_cast<char>('A' + i);
			else if (i == 26) std::strcpy(label, "SPACE");
			else if (i == 27) std::strcpy(label, "DELETE");
			else std::strcpy(label, "DONE");
			uiText(label, x + 5.0f, y + 4.0f, GU_RGBA(255,242,211,255));
		}
		uiText("CROSS TYPE   CIRCLE DELETE   SQUARE CANCEL   START DONE", 44.0f, 225.0f, GU_RGBA(205,184,145,255));
	}
	else if (s_classPicking >= 0)
	{
		const int count = pspClassChoiceCount(s_classPicking);
		const int first = std::max(0, std::min(s_classOption - 4, count - 7));
		uiText("CHOOSE", 40.0f, 56.0f, GU_RGBA(239,211,157,255));
		for (int i = first; i < std::min(count, first + 8); ++i)
		{
			const float y = 82.0f + (i - first) * 19.0f;
			if (i == s_classOption)
				uiRect(40.0f, y - 2.0f, 400.0f, 18.0f, GU_RGBA(77,59,34,255));
			std::string label = pspClassChoiceLabel(session.w, s_classPicking, i);
			if (i == pspClassCurrentChoice(session.classDraft, s_classPicking)) label += " *";
			uiText(label.c_str(), 48.0f, y, GU_RGBA(255,242,211,255));
		}
		uiText("CROSS CHOOSE   CIRCLE BACK", 40.0f, 226.0f, GU_RGBA(205,184,145,255));
	}
	else
	{
		ClassDef& c = session.classDraft;
		const char* labels[] = { "NAME", "SPECIALIZATION", "FAVORED ATTRIBUTE 1", "FAVORED ATTRIBUTE 2",
			"MAJOR 1", "MAJOR 2", "MAJOR 3", "MAJOR 4", "MAJOR 5",
			"MINOR 1", "MINOR 2", "MINOR 3", "MINOR 4", "MINOR 5", "DESCRIPTION", "BACK", "ACCEPT" };
		for (int field = 0; field <= PSP_CF_OK; ++field)
		{
			float x = 38.0f, y = 52.0f;
			if (field <= PSP_CF_ATTR1)
				y = 52.0f + field * 17.0f;
			if (field >= PSP_CF_MAJOR0 && field < PSP_CF_MINOR0)
				x = 36.0f, y = 120.0f + (field - PSP_CF_MAJOR0) * 18.0f;
			else if (field >= PSP_CF_MINOR0 && field < PSP_CF_DESC)
				x = 248.0f, y = 120.0f + (field - PSP_CF_MINOR0) * 18.0f;
			else if (field == PSP_CF_DESC)
				y = 215.0f;
			else if (field == PSP_CF_BACK)
				x = 265.0f, y = 215.0f;
			else if (field == PSP_CF_OK)
				x = 360.0f, y = 215.0f;
			if (field == s_classField)
				uiRect(x - 5.0f, y - 2.0f, field == PSP_CF_DESC ? 210.0f : field >= PSP_CF_BACK ? 95.0f : 202.0f, 14.0f, GU_RGBA(77,59,34,255));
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
			uiText(line.c_str(), x, y, field == s_classField ? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
		}
		uiText("UP/DOWN MOVE   CROSS EDIT   CIRCLE BACK", 38.0f, 239.0f, GU_RGBA(205,184,145,255));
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
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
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
			uiRect(40.0f, y - 2.0f, 400.0f, 16.0f, GU_RGBA(77, 59, 34, 255));
		const Object* object = session.w.game.object(item.id);
		std::string label = object ? object->name.str() : item.id;
		label += " x" + std::to_string(std::max(0, item.count - item.dealt));
		if (item.dealt > 0)
			label += " [DEAL " + std::to_string(item.dealt) + "]";
		if (label.size() > 39)
			label.resize(39);
		uiText(label.c_str(), 48.0f, y, i == s_barterFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		const std::string price = std::to_string(item.price) + "G";
		uiText(price.c_str(), 394.0f, y, GU_RGBA(205, 184, 145, 255));
	}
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
		uiText("CROSS ADD/EDIT  LEFT/RIGHT HAGGLE", 46.0f, 226.0f, GU_RGBA(205, 184, 145, 255));
		uiText("TRIANGLE OFFER  SQUARE CLEAR  CIRCLE DONE", 46.0f, 240.0f,
			GU_RGBA(205, 184, 145, 255));
	}
	sceGuEnable(GU_DEPTH_TEST);
}

std::vector<std::string> pspDialogueTextLines(const Session& session)
{
	std::vector<std::string> lines;
	for (const DialogueEntry& entry : session.dlg.history)
	{
		if (!entry.header.empty())
			lines.push_back(entry.header);
		std::string line;
		for (char c : entry.text)
		{
			if (c == '\n' || line.size() >= 30)
			{
				lines.push_back(line);
				line.clear();
				if (c == '\n')
					continue;
			}
			line.push_back(c);
		}
		if (!line.empty())
			lines.push_back(line);
	}
	return lines;
}

void drawPspDialogue(Session& session)
{
	if (s_dialogueRevision != session.dlg.revision)
	{
		s_dialogueRevision = session.dlg.revision;
		s_dialogueFocus = 0;
		const int count = static_cast<int>(pspDialogueTextLines(session).size());
		s_dialogueScroll = std::max(0, count - 6);
	}
	const std::vector<std::string> rows = pspDialogueRows(session);
	const std::vector<std::string> textLines = pspDialogueTextLines(session);
	if (s_dialogueFocus >= static_cast<int>(rows.size()))
		s_dialogueFocus = rows.empty() ? 0 : static_cast<int>(rows.size()) - 1;
	s_dialogueScroll = std::max(0, std::min(s_dialogueScroll, std::max(0, static_cast<int>(textLines.size()) - 6)));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	if (session.dlg.ref >= 0 && session.dlg.ref < static_cast<int>(session.w.refs.size()))
	{
		const Ref& speaker = session.w.refs[session.dlg.ref];
		const std::string name = speaker.actor >= 0 && speaker.actor < static_cast<int>(session.w.game.actors.size())
			? session.w.game.actors[speaker.actor].name.str() : speaker.id.str();
		uiText(name.c_str(), 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	}
	for (int i = s_dialogueScroll; i < static_cast<int>(textLines.size()) && i < s_dialogueScroll + 6; ++i)
		uiText(textLines[i].c_str(), 46.0f, 58.0f + (i - s_dialogueScroll) * 13.0f,
			GU_RGBA(239, 232, 215, 255));
	const int first = std::max(0, s_dialogueFocus - 4);
	const int last = std::min(static_cast<int>(rows.size()), first + 5);
	for (int i = first; i < last; ++i)
	{
		const float y = 151.0f + (i - first) * 17.0f;
		if (i == s_dialogueFocus)
			uiRect(40.0f, y - 2.0f, 400.0f, 16.0f, GU_RGBA(77, 59, 34, 255));
		uiText(rows[i].c_str(), 48.0f, y, i == s_dialogueFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	uiText("L R SCROLL", 46.0f, 224.0f, GU_RGBA(205, 184, 145, 255));
	uiText("CROSS SELECT CIRCLE EXIT", 46.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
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
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185,143,78,255));
	uiText("TRAVEL", 46.0f, 35.0f, GU_RGBA(239,211,157,255));
	char gold[32];
	std::snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	uiText(gold, 340.0f, 35.0f, GU_RGBA(205,184,145,255));
	for (int i = s_travelScroll; i < count && i < s_travelScroll + 6; ++i)
	{
		const float y = 69.0f + (i - s_travelScroll) * 24.0f;
		if (i == s_travelFocus)
			uiRect(42.0f, y - 3.0f, 396.0f, 21.0f, GU_RGBA(77,59,34,255));
		std::string label = session.w.game.cellLabel(definition.travel[i].cell);
		label += "   " + std::to_string(session.travelPrice(ref, definition.travel[i])) + "G";
		if (label.size() > 40) label.resize(40);
		uiText(label.c_str(), 50.0f, y, i == s_travelFocus ? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
	}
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
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("PERSUASION", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	const std::string disposition = "DISPOSITION " + std::to_string(session.w.disposition(session.dlg.ref));
	uiText(disposition.c_str(), 280.0f, 35.0f, GU_RGBA(205, 184, 145, 255));
	for (int i = 0; i < 6; ++i)
	{
		const int y = 66 + i * 22;
		const bool affordable = costs[i] <= gold;
		if (i == s_persuadeFocus)
			uiRect(40.0f, y - 2.0f, 400.0f, 20.0f, GU_RGBA(77, 59, 34, 255));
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
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("SPELLS", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	char gold[32];
	snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	uiText(gold, 342.0f, 35.0f, GU_RGBA(205, 184, 145, 255));
	if (spells.empty())
		uiText("NOTHING YOU DO NOT ALREADY KNOW", 48.0f, 68.0f, GU_RGBA(205, 184, 145, 255));
	for (int i = 0; i < static_cast<int>(spells.size()); ++i)
	{
		const int y = 61 + (i - std::max(0, s_spellShopFocus - 5)) * 17;
		if (i < std::max(0, s_spellShopFocus - 5) || i >= std::max(0, s_spellShopFocus - 5) + 9)
			continue;
		const SpellDef& spell = session.w.game.spells.at(spells[i]);
		if (i == s_spellShopFocus)
			uiRect(40.0f, y - 2.0f, 400.0f, 16.0f, GU_RGBA(77, 59, 34, 255));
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
	uiText("CROSS LEARN SELECTED SPELL", 46.0f, 224.0f, GU_RGBA(205, 184, 145, 255));
	uiText("UP/DOWN SELECT  CIRCLE DONE", 46.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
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
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("TRAINING", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	char gold[32];
	snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	uiText(gold, 342.0f, 35.0f, GU_RGBA(205, 184, 145, 255));
	uiText(title.c_str(), 46.0f, 53.0f, GU_RGBA(239, 211, 157, 255));
	for (int i = 0; i < 3; ++i)
	{
		const int y = 81 + i * 31;
		if (i == s_trainingFocus)
			uiRect(40.0f, y - 3.0f, 400.0f, 24.0f, GU_RGBA(77, 59, 34, 255));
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
	uiText("UP/DOWN SELECT  CIRCLE DONE", 46.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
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
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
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
			uiRect(40.0f, y - 2.0f, 400.0f, 18.0f, GU_RGBA(77, 59, 34, 255));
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
	uiText(session.repairRef >= 0 ? "CROSS REPAIR   UP/DOWN SELECT   CIRCLE BACK"
		: "CROSS TRY REPAIR   UP/DOWN SELECT   CIRCLE INVENTORY", 46.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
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
	uiRect(20.0f, 14.0f, 440.0f, 244.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(20.0f, 14.0f, 440.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("ENCHANTING", 36.0f, 27.0f, GU_RGBA(239, 211, 157, 255));
	char gold[32];
	snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	uiText(gold, 366.0f, 27.0f, GU_RGBA(205, 184, 145, 255));
	auto row = [&](int focus, int y, const std::string& label, const std::string& value) {
		if (s_enchantFocus == focus)
			uiRect(31.0f, static_cast<float>(y - 2), 410.0f, 17.0f, GU_RGBA(77, 59, 34, 255));
		uiText(label.c_str(), 38.0f, static_cast<float>(y), GU_RGBA(158, 143, 119, 255));
		uiText(value.c_str(), 132.0f, static_cast<float>(y), s_enchantFocus == focus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	};
	const Object* gem = session.enchantGem >= 0 ? session.w.game.object(session.w.inventory[session.enchantGem].id) : nullptr;
	row(0, 46, "ITEM", item ? item->name : "None available");
	row(1, 64, "SOUL GEM", gem ? gem->name + " / " + std::to_string(soul) : "None available");
	row(2, 82, "CAST TYPE", session.enchantType >= 0 ? kCastNames[session.enchantType] : "Unavailable");
	uiText("KNOWN EFFECTS", 38.0f, 105.0f, GU_RGBA(239, 211, 157, 255));
	if (known.empty())
		uiText("Learn spells to discover effects", 42.0f, 122.0f, GU_RGBA(150, 135, 112, 255));
	for (int i = 0; i < 4 && s_enchantCatalogFocus + i < static_cast<int>(known.size()); ++i)
	{
		const int index = s_enchantCatalogFocus + i;
		const int y = 120 + i * 15;
		if (s_enchantFocus == 3 && i == 0)
			uiRect(34.0f, static_cast<float>(y - 2), 188.0f, 14.0f, GU_RGBA(77, 59, 34, 255));
		std::string label = session.effectLabel(known[index].effect, -1, -1);
		if (label.size() > 25) label.resize(25);
		uiText(label.c_str(), 40.0f, static_cast<float>(y), s_enchantFocus == 3 && i == 0
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	uiText("EFFECTS", 250.0f, 105.0f, GU_RGBA(239, 211, 157, 255));
	for (int i = 0; i < 4 && i < static_cast<int>(session.makeEffects.size()); ++i)
	{
		const SpellEffect& effect = session.makeEffects[i];
		static const char* const ranges[] = { "Self", "Touch", "Target" };
		const int y = 120 + i * 15;
		if (s_enchantFocus == 4 && i == s_enchantEffectFocus)
			uiRect(244.0f, static_cast<float>(y - 2), 198.0f, 14.0f, GU_RGBA(77, 59, 34, 255));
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
	uiText(metrics, 38.0f, 187.0f, calc.points <= calc.capacity ? GU_RGBA(205, 184, 145, 255) : GU_RGBA(220, 100, 84, 255));
	if (session.enchanterRef >= 0)
		snprintf(metrics, sizeof(metrics), "PRICE %dG", calc.price);
	else
		snprintf(metrics, sizeof(metrics), "CHANCE %d%%", std::max(0, static_cast<int>(calc.chance)));
	uiText(metrics, 38.0f, 204.0f, GU_RGBA(205, 184, 145, 255));
	static const char* const editFields[5] = { "RANGE", "MINIMUM", "MAXIMUM", "DURATION", "AREA" };
	uiText((std::string("EDIT ") + editFields[s_enchantEditField]).c_str(), 250.0f, 204.0f,
		GU_RGBA(158, 143, 119, 255));
	const std::string name = session.makeName.empty() ? "(unnamed)" : session.makeName;
	row(5, 221, "NAME", name);
	row(6, 239, session.enchanterRef >= 0 ? "BUY" : "ENCHANT", session.enchanterRef >= 0
		? std::to_string(calc.price) + "G" : "Attempt creation");
	uiText("UP/DOWN FOCUS  L/R EFFECT  LEFT/RIGHT EDIT  SQUARE FIELD  CROSS SELECT  TRIANGLE REMOVE  CIRCLE BACK",
		28.0f, 251.0f, GU_RGBA(175, 159, 134, 255));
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
				uiRect(static_cast<float>(x - 3), static_cast<float>(y - 2), 145.0f, 20.0f, GU_RGBA(77, 59, 34, 255));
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
	uiRect(20.0f, 14.0f, 440.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("SPELLMAKING", 36.0f, 27.0f, GU_RGBA(239, 211, 157, 255));
	char gold[32];
	snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	uiText(gold, 366.0f, 27.0f, GU_RGBA(205, 184, 145, 255));
	uiText("KNOWN EFFECTS", 38.0f, 49.0f, GU_RGBA(239, 211, 157, 255));
	uiText("SPELL EFFECTS", 250.0f, 49.0f, GU_RGBA(239, 211, 157, 255));
	if (known.empty())
		uiText("Learn spells to discover effects", 42.0f, 69.0f, GU_RGBA(150, 135, 112, 255));
	for (int i = 0; i < 8 && s_enchantCatalogFocus + i < static_cast<int>(known.size()); ++i)
	{
		const int index = s_enchantCatalogFocus + i;
		const int y = 66 + i * 15;
		if (s_enchantFocus == 0 && i == 0)
			uiRect(34.0f, static_cast<float>(y - 2), 188.0f, 14.0f, GU_RGBA(77, 59, 34, 255));
		std::string label = session.effectLabel(known[index].effect, -1, -1);
		if (label.size() > 25) label.resize(25);
		uiText(label.c_str(), 40.0f, static_cast<float>(y), s_enchantFocus == 0 && i == 0
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	for (int i = 0; i < 8 && i < static_cast<int>(session.makeEffects.size()); ++i)
	{
		const SpellEffect& effect = session.makeEffects[i];
		const int y = 66 + i * 15;
		if (s_enchantFocus == 1 && i == s_enchantEffectFocus)
			uiRect(244.0f, static_cast<float>(y - 2), 198.0f, 14.0f, GU_RGBA(77, 59, 34, 255));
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
	uiText(info, 38.0f, 194.0f, GU_RGBA(205, 184, 145, 255));
	uiText((std::string("NAME: ") + (session.makeName.empty() ? "(unnamed)" : session.makeName)).c_str(),
		38.0f, 214.0f, s_enchantFocus == 2 ? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	uiText((std::string("EDIT ") + editFields[s_enchantEditField]).c_str(),
		300.0f, 214.0f, GU_RGBA(158, 143, 119, 255));
	uiText("CROSS ADD / RENAME / BUY  UP/DOWN FOCUS  L/R EFFECT  SQUARE FIELD",
		28.0f, 235.0f, GU_RGBA(175, 159, 134, 255));
	uiText("LEFT/RIGHT EDIT  TRIANGLE REMOVE  CIRCLE BACK", 28.0f, 251.0f, GU_RGBA(175, 159, 134, 255));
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
				uiRect(static_cast<float>(x - 3), static_cast<float>(y - 2), 145.0f, 20.0f, GU_RGBA(77, 59, 34, 255));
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
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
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
			uiRect(40.0f, y - 2.0f, 400.0f, 15.0f, GU_RGBA(77, 59, 34, 255));
		std::string label = object ? object->name.str() : "Unknown item";
		if (amount > 1)
			label += " x" + std::to_string(amount);
		if (label.size() > 49)
			label.resize(49);
		uiText(label.c_str(), 48.0f, y, row == s_containerFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	if (session.companionWarning)
	{
		uiRect(45.0f, 88.0f, 390.0f, 82.0f, GU_RGBA(12, 10, 8, 245));
		uiText("COMPANION WILL LEAVE IF YOU CLOSE", 60.0f, 103.0f, GU_RGBA(255, 211, 157, 255));
		uiText("CROSS LET THEM LEAVE  CIRCLE RETURN", 60.0f, 133.0f, GU_RGBA(239, 232, 215, 255));
	}
	const bool corpse = (container.recType == REC_NPC_ || container.recType == REC_CREA) && container.dead;
	uiText(canPut ? "UP/DOWN SELECT  CROSS TRANSFER  L/R PAGE" : "UP/DOWN SELECT  CROSS TAKE",
		46.0f, 224.0f, GU_RGBA(205, 184, 145, 255));
	uiText(corpse ? "SQUARE TAKE ALL  TRIANGLE DISPOSE  CIRCLE CLOSE" :
		(putting ? "CIRCLE CLOSE" : "SQUARE TAKE ALL  CIRCLE CLOSE"),
		46.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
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
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("INVENTORY", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	static const char* const tabKeys[5] = { "salltab", "sweapontab", "sappareltab", "smagictab", "smisctab" };
	static const char* const tabNames[5] = { "All", "Weapon", "Apparel", "Magic", "Misc" };
	const int tab = std::max(0, std::min(session.invTab, 4));
	const std::string filter = "FILTER: " + session.w.game.gmstLabel(tabKeys[tab], tabNames[tab]) + "  LEFT/RIGHT";
	uiText(filter.c_str(), 46.0f, 50.0f, GU_RGBA(205,184,145,255));
	char gold[24];
	snprintf(gold, sizeof(gold), "GOLD %d", session.w.itemCount("gold_001"));
	uiText(gold, 342.0f, 35.0f, GU_RGBA(205, 184, 145, 255));
	if (rows.empty())
		uiText("NO ITEMS", 48.0f, 68.0f, GU_RGBA(205, 184, 145, 255));
	const int first = std::max(0, s_inventoryFocus - 4);
	const int last = std::min(static_cast<int>(rows.size()), first + 8);
	for (int i = first; i < last; ++i)
	{
		const InventoryItem& item = session.w.inventory[rows[i]];
		const Object* object = session.w.game.object(item.id);
		std::string label = object ? object->name.str() : item.id;
		if (item.count > 1)
			label += " X " + std::to_string(item.count);
		if (item.equipped)
			label = "* " + label;
		const float y = 68.0f + (i - first) * 17.0f;
		if (i == s_inventoryFocus)
			uiRect(40.0f, y - 2.0f, 400.0f, 17.0f, GU_RGBA(77, 59, 34, 255));
		uiText(label.c_str(), 48.0f, y, i == s_inventoryFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	if (!rows.empty() && s_inventoryFocus >= 0 && s_inventoryFocus < static_cast<int>(rows.size()))
	{
		const InventoryItem& item = session.w.inventory[rows[s_inventoryFocus]];
		const Object* object = session.w.game.object(item.id);
		if (object)
		{
			char details[32];
			snprintf(details, sizeof(details), "WEIGHT %d", static_cast<int>(object->weight * item.count));
			uiText(details, 48.0f, 203.0f, GU_RGBA(205, 184, 145, 255));
		}
	}
	uiText("CROSS USE  SQUARE DROP  TRI ENCHANT", 46.0f, 219.0f, GU_RGBA(205,184,145,255));
	uiText("L+DPAD QUICKKEY  L+TRI CHARGE  CIRCLE BACK", 46.0f, 234.0f, GU_RGBA(205, 184, 145, 255));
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
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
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
			uiRect(40.0f, y - 2.0f, 203.0f, 16.0f, GU_RGBA(77,59,34,255));
		uiText(label.c_str(), 47.0f, y, row == s_alchemyFocus && s_alchemyPane == 0
			? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
	}
	uiText("CHOSEN", 260.0f, 72.0f, GU_RGBA(239,211,157,255));
	if (session.alchemySlots.empty())
		uiText("SELECT TWO OR MORE", 260.0f, 92.0f, GU_RGBA(150,140,120,255));
	for (size_t i = 0; i < session.alchemySlots.size() && i < 4; ++i)
	{
		const Object* object = session.w.game.object(session.alchemySlots[i]);
		std::string label = object ? object->name.str() : session.alchemySlots[i];
		if (label.size() > 25) label.resize(25);
		const int y = 91 + static_cast<int>(i) * 18;
		if (s_alchemyPane == 1 && static_cast<int>(i) == s_alchemyFocus)
			uiRect(252.0f, y - 2.0f, 184.0f, 17.0f, GU_RGBA(77,59,34,255));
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
	uiText("LEFT/RIGHT PANE  CROSS ADD/REMOVE", 46.0f, 230.0f, GU_RGBA(205,184,145,255));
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
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	uiText("RECHARGE ENCHANTED ITEM", 46.0f, 35.0f, GU_RGBA(239, 211, 157, 255));
	const Object* gemObject = session.w.game.object(session.w.inventory[gem].id);
	const std::string gemLabel = (gemObject ? gemObject->name.str() : session.w.inventory[gem].id)
		+ "   SOUL " + std::to_string(session.w.soulValue(session.w.inventory[gem]));
	uiText(gemLabel.c_str(), 46.0f, 53.0f, GU_RGBA(205, 184, 145, 255));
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
			uiRect(40.0f, static_cast<float>(y - 2), 400.0f, 17.0f, GU_RGBA(77, 59, 34, 255));
		std::string label = object ? object->name.str() : item.id;
		if (label.size() > 30) label.resize(30);
		uiText(label.c_str(), 48.0f, static_cast<float>(y), index == s_rechargeFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
		const std::string chargeLabel = std::to_string(charge) + "/" + std::to_string(maxCharge);
		uiText(chargeLabel.c_str(), 390.0f, static_cast<float>(y), GU_RGBA(205, 184, 145, 255));
	}
	uiText("UP/DOWN SELECT  CROSS RECHARGE  CIRCLE BACK", 46.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

std::vector<std::string> pspBookLines(const std::string& text)
{
	std::vector<std::string> lines;
	std::string line, word;
	auto flushWord = [&]() {
		if (word.empty())
			return;
		if (!line.empty() && line.size() + word.size() + 1 > 30)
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
			size_t end = text.find("]]", i + 6);
			if (end == std::string::npos)
				break;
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

void drawPspBook(Session& session)
{
	const Object* object = session.bookRef >= 0 && session.bookRef < static_cast<int>(session.w.refs.size())
		? session.w.refs[session.bookRef].obj : session.w.game.object(session.bookItem);
	if (!object)
	{
		session.closeScreen();
		return;
	}
	const std::string key = object->id.str() + ":" + std::to_string(session.bookRef);
	if (key != s_bookKey)
	{
		session.readBook(object);
		s_bookKey = key;
		s_bookText = dialogueSubstitute(session.w, object->text.str(), session.bookRef);
		const std::string& text = s_bookText;
		s_bookPages.clear();
		const std::vector<std::string> lines = pspBookLines(text);
		for (size_t i = 0; i < lines.size(); i += 12)
		{
			std::string page;
			for (size_t j = i; j < lines.size() && j < i + 12; ++j)
			{
				if (!page.empty()) page.push_back('\n');
				page += lines[j];
			}
			s_bookPages.push_back(page);
		}
		session.bookSpread = 0;
	}
	if (s_bookPages.empty())
		s_bookPages.push_back("");
	session.bookSpread = std::max(0, std::min(session.bookSpread, static_cast<int>(s_bookPages.size()) - 1));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(54, 43, 29, 255));
	uiRect(38.0f, 30.0f, 404.0f, 204.0f, GU_RGBA(219, 199, 157, 255));
	const std::string title = object->name.str();
	uiText(title.c_str(), 52.0f, 43.0f, GU_RGBA(52, 40, 26, 255));
	const std::string& page = s_bookPages[session.bookSpread];
	float y = 67.0f;
	for (size_t i = 0; i < page.size();)
	{
		size_t end = page.find('\n', i);
		if (end == std::string::npos) end = page.size();
		char line[31];
		const size_t length = std::min(sizeof(line) - 1, end - i);
		memcpy(line, page.data() + i, length);
		line[length] = '\0';
		uiText(line, 52.0f, y, GU_RGBA(39, 31, 23, 255));
		y += 13.0f;
		i = end + 1;
	}
	char pageNumber[24];
	snprintf(pageNumber, sizeof(pageNumber), "%d OF %d", session.bookSpread + 1, static_cast<int>(s_bookPages.size()));
	uiText(pageNumber, 52.0f, 210.0f, GU_RGBA(52, 40, 26, 255));
	uiText("LEFT RIGHT TURN CIRCLE CLOSE", 52.0f, 232.0f, GU_RGBA(205, 184, 145, 255));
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
	uiRect(28.0f, 20.0f, 424.0f, 232.0f, GU_RGBA(26, 22, 18, 245));
	uiRect(28.0f, 20.0f, 424.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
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
				uiRect(40.0f, y - 2.0f, 400.0f, 16.0f, GU_RGBA(77,59,34,255));
			std::string title = topicNames[i];
			if (title.size() > 45) title.resize(45);
			uiText(title.c_str(), 48.0f, y, i == s_journalFocus
				? GU_RGBA(255,242,211,255) : GU_RGBA(205,184,145,255));
		}
	}
	else if (current < 0)
		uiText(topics ? "NO TOPICS RECORDED" : "NO QUEST ENTRIES", 46.0f, 66.0f, GU_RGBA(205, 184, 145, 255));
	else
	{
		uiText(s_journalTitle.c_str(), 46.0f, 58.0f, GU_RGBA(239, 211, 157, 255));
		if (!topics && !entryLinks.empty())
		{
			std::string link = "LINK: " + entryLinks[s_journalLinkFocus];
			if (link.size() > 41) link.resize(41);
			uiText(link.c_str(), 46.0f, 72.0f, GU_RGBA(185,143,78,255));
		}
		for (int i = s_journalScroll; i < static_cast<int>(s_journalLines.size()) && i < s_journalScroll + 10; ++i)
		{
			const float y = (entryLinks.empty() ? 81.0f : 88.0f) + (i - s_journalScroll) * 12.0f;
			uiText(s_journalLines[i].c_str(), 46.0f, y, GU_RGBA(239, 232, 215, 255));
		}
		char entryNo[32];
			snprintf(entryNo, sizeof(entryNo), topics ? "TOPIC %d OF %d" : "ENTRY %d OF %d",
				s_journalFocus + 1, count);
		uiText(entryNo, 322.0f, 35.0f, GU_RGBA(205, 184, 145, 255));
	}
	uiText(topics && !s_journalTopicOpen ? "UP DOWN BROWSE CROSS OPEN" : topics ? "L R SCROLL TEXT" : "LEFT RIGHT QUESTLINE UP DOWN ENTRY", 46.0f, 224.0f, GU_RGBA(205, 184, 145, 255));
	uiText(topics && s_journalTopicOpen ? "CIRCLE BACK TRIANGLE TAB" : !topics && !entryLinks.empty() ? "SQUARE LINK CROSS OPEN" : "SELECT SEARCH TRIANGLE TAB CIRCLE", 46.0f, 238.0f, GU_RGBA(205, 184, 145, 255));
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
	case SCR_RACE:
		if (s_raceMode == 0)
		{
			for (const RaceDef& race : session.w.game.races)
				if (race.playable && race.name == rows[s_chargenFocus])
				{
					if (lower(session.w.stats.race) != lower(race.id))
					{
						session.w.stats.head.clear();
						session.w.stats.hair.clear();
					}
					session.w.stats.race = race.id;
					session.w.recomputeStats();
					pspLogf("chargen: race %s %s", race.id.c_str(), session.w.stats.female ? "female" : "male");
					s_raceMode = 1;
					s_chargenFocus = 0;
					return;
				}
		}
		else if (s_raceMode == 1 || s_raceMode == 2)
		{
			const bool hair = s_raceMode == 2;
			const auto* choices = playerHeadChoices(session.w, hair);
			if (choices && s_chargenFocus < static_cast<int>(choices->size()))
			{
				if (hair)
					session.w.stats.hair = (*choices)[s_chargenFocus].first.str();
				else
					session.w.stats.head = (*choices)[s_chargenFocus].first.str();
			}
			++s_raceMode;
			s_chargenFocus = 0;
		}
		else
			session.closeScreen();
		return;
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

void drawPspHud(const World& world)
{
	// This native first-pass HUD uses only GU primitives, so it remains visible over the
	// 3D framebuffer without depending on the inherited Citro2D widget backend.
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	const float values[3] = { world.stats.health, world.stats.magicka, world.stats.fatigue };
	const float maxima[3] = { world.stats.healthMax, world.stats.magickaMax, world.stats.fatigueMax };
	const unsigned int colors[3] = {
		static_cast<unsigned int>(GU_RGBA(202, 48, 36, 255)),
		static_cast<unsigned int>(GU_RGBA(64, 106, 224, 255)),
		static_cast<unsigned int>(GU_RGBA(54, 176, 82, 255))
	};
	for (int i = 0; i < 3; ++i)
	{
		const float x = 14.0f + i * 112.0f;
		uiRect(x, 244.0f, 104.0f, 10.0f, GU_RGBA(12, 10, 8, 255));
		const float fraction = maxima[i] > 0.0f ? std::max(0.0f, std::min(1.0f, values[i] / maxima[i])) : 0.0f;
		uiRect(x + 2.0f, 246.0f, 100.0f * fraction, 6.0f, colors[i]);
	}
	// A small fixed crosshair keeps the aim point legible at the PSP's native resolution.
	uiRect(237.0f, 135.0f, 6.0f, 2.0f, GU_RGBA(232, 224, 200, 220));
	uiRect(239.0f, 133.0f, 2.0f, 6.0f, GU_RGBA(232, 224, 200, 220));
	sceGuEnable(GU_DEPTH_TEST);
}

// A script's message box: the game's own tutorial text, and its buttons (Ok, and the few that ask something).
void drawPspMessage(Session& session)
{
	if (session.messages.empty())
		return;
	const MessageState& message = session.messages.front();
	const int buttons = static_cast<int>(message.buttons.size());
	if (s_messageFocus >= buttons)
		s_messageFocus = std::max(0, buttons - 1);
	// 5x7 glyphs at twice their size advance twelve pixels, so a line holds thirty-nine
	std::vector<std::string> lines;
	std::string line;
	for (char c : message.text)
	{
		if (c == '\n' || line.size() >= 39)
		{
			lines.push_back(line);
			line.clear();
			if (c == '\n')
				continue;
		}
		line.push_back(c);
	}
	if (!line.empty())
		lines.push_back(line);
	const int rows = 10;
	s_messageScroll = std::max(0, std::min(s_messageScroll, std::max(0, static_cast<int>(lines.size()) - rows)));
	sceGuDisable(GU_TEXTURE_2D);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_CULL_FACE);
	uiRect(24.0f, 18.0f, 432.0f, 236.0f, GU_RGBA(26, 22, 18, 248));
	uiRect(24.0f, 18.0f, 432.0f, 2.0f, GU_RGBA(185, 143, 78, 255));
	for (int i = s_messageScroll; i < static_cast<int>(lines.size()) && i < s_messageScroll + rows; ++i)
		uiText(lines[i].c_str(), 40.0f, 32.0f + (i - s_messageScroll) * 13.0f, GU_RGBA(239, 232, 215, 255));
	const float buttonTop = 190.0f;
	const float width = buttons > 0 ? 400.0f / buttons : 0.0f;
	for (int i = 0; i < buttons; ++i)
	{
		const float x = 40.0f + i * width;
		if (i == s_messageFocus)
			uiRect(x, buttonTop, width - 6.0f, 22.0f, GU_RGBA(77, 59, 34, 255));
		uiText(message.buttons[i].c_str(), x + 8.0f, buttonTop + 4.0f, i == s_messageFocus
			? GU_RGBA(255, 242, 211, 255) : GU_RGBA(205, 184, 145, 255));
	}
	uiText(lines.size() > static_cast<size_t>(rows) ? "L R SCROLL   CROSS OK" : "CROSS OK",
		40.0f, 222.0f, GU_RGBA(205, 184, 145, 255));
	sceGuEnable(GU_DEPTH_TEST);
}

bool restartSessionFromSave(const std::string& path)
{
	const bool newGame = path == kAutosavePath;
	s_inputState = PspGameplayInputState{};
	s_bookText.clear();
	s_bookKey.clear();
	s_bookPages.clear();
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
	g_profile.reloadingSave = !newGame;
	if (!newGame)
	{
		// (the distant land stayed from the last session; a save's load has the tables kept as well and the cell needs
		// the room more than the far horizon does. It comes back with the next new game)
		distantFree();
		g_profile.skipDistantOnLoad = true;
	}
	if (s_session.start(s_dataRoot.c_str(), newGame ? s_startCell : std::string(), savePath))
	{
		pspInputSetDeadZone(g_stickZonePct / 100.0f);
		s_session.vm.load(s_session.w);
		s_session.warmWeapon();
		if (newGame)
			pspLogf("starting a new game after death");
		else
			pspLogf("loaded save %s", path.c_str());
		s_menuMode = 0;
		s_menuFocus = 0;
		s_menuNotice = false;
		g_profile.reloadingSave = false;
		g_profile.skipDistantOnLoad = false;
		return true;
	}

	g_profile.reloadingSave = false;
	g_profile.skipDistantOnLoad = false;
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
	s_dataRoot = dataRoot;
	s_startCell = cellFile;
	s_nameBuffer.clear();
	s_nameCursor = 0;
	s_session.dataDir = s_dataRoot.c_str();
	// (the cells' arena: a cell read's blocks go here and go with the cell, as on the 3DS - platform/new_psp.cpp. 2 MB:
	// only 610 KB of it is in use, but at 1 MB the blocks that no longer fit come from the heap and fragment it, which
	// cost more than the megabyte it freed (measured: two exterior cells left 48 KB free with 2 MB and 0 KB with 1 MB,
	// and the game stopped before drawing a frame). Textures still come from the heap: the GE wants them 64-byte
	// aligned and the arena aligns to 8)
	cellArenaInit(1536u << 10);
	// (before the cell: the water surface's frames need 164 KB and after a cell there are tens of KB free)
	pspRendererLoadWaterFrames(dataRoot);
	consoleProfileInit(false, pspHeapFreeBytes());
	if (!audioInit(dataRoot))
	{
		pspLogf("PSP audio initialization failed; refusing a silent game session");
		return -1;
	}
	s_runtimeInitialized = true;
	s_audioReportAt = sceKernelGetSystemTimeLow();
	if (!s_session.start(dataRoot, cellFile))
	{
		s_session.shutdown();
		audioExit();
		pspRendererFreeWaterFrames();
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
	return 1;
}

extern "C" int pspCellRuntimeUpdate(const PspInputSnapshot* pad, float dt)
{
	if (!s_loaded || !pad)
		return 0;
	const uint32_t audioReportNow = sceKernelGetSystemTimeLow();
	if ((uint32_t)(audioReportNow - s_audioReportAt) >= 1000000U)
	{
		logf("audio: streamed playback underruns=%lu", static_cast<unsigned long>(pspAudioStreamUnderruns()));
		s_audioReportAt = audioReportNow;
	}
	if (s_session.screen == SCR_AUDIO || s_session.screen == SCR_LOOK)
	{
		s_optionsTab = s_session.screen == SCR_AUDIO ? 1 : 2;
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
			s_menuMode = 0;
			s_menuNotice = false;
		}
		else if (wasOpen && s_session.screen != SCR_GAMEMENU)
			s_menuMode = 0;
	}
	const bool menu = s_session.menuOpen() || s_session.wantName;
	const float lookScale = g_lookSpeed / 100.0f;
	const PspGameplayInputOptions options = { lookScale, lookScale, g_invertY ? 1 : 0 };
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
		const int lastTextScroll = std::max(0, static_cast<int>(pspDialogueTextLines(s_session).size()) - 6);
		if ((pad->pressed & PSP_CTRL_LTRIGGER) && s_dialogueScroll > 0)
			--s_dialogueScroll;
		if ((pad->pressed & PSP_CTRL_RTRIGGER) && s_dialogueScroll < lastTextScroll)
			++s_dialogueScroll;
		if (!rows.empty() && (pad->pressed & PSP_CTRL_UP))
			s_dialogueFocus = (s_dialogueFocus + static_cast<int>(rows.size()) - 1) % static_cast<int>(rows.size());
		if (!rows.empty() && (pad->pressed & PSP_CTRL_DOWN))
			s_dialogueFocus = (s_dialogueFocus + 1) % static_cast<int>(rows.size());
		if (pad->released & PSP_CTRL_CIRCLE)
			s_session.closeScreen();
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
				dialogueTopic(s_session.dlg, s_session.w, s_session, rows[s_dialogueFocus - serviceCount]);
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
			if ((pad->held & PSP_CTRL_LTRIGGER) && !rows.empty()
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
			if (!quickAssigned && (pad->pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)))
			{
				const int direction = (pad->pressed & PSP_CTRL_RIGHT) ? 1 : -1;
				s_session.invTab = (s_session.invTab + direction + 5) % 5;
				s_inventoryFocus = 0;
				rows = pspInventoryRows(s_session);
			}
			if (!quickAssigned && !rows.empty() && (pad->pressed & PSP_CTRL_UP))
				s_inventoryFocus = (s_inventoryFocus + static_cast<int>(rows.size()) - 1) % static_cast<int>(rows.size());
			if (!quickAssigned && !rows.empty() && (pad->pressed & PSP_CTRL_DOWN))
				s_inventoryFocus = (s_inventoryFocus + 1) % static_cast<int>(rows.size());
			if (!quickAssigned && (pad->released & PSP_CTRL_CIRCLE))
				s_session.closeScreen();
			else if (!quickAssigned && (pad->released & PSP_CTRL_CROSS) && !rows.empty())
				acceptPspInventoryChoice(s_session, false);
			else if (!quickAssigned && (pad->released & PSP_CTRL_TRIANGLE) && !rows.empty())
			{
				if (pad->held & PSP_CTRL_LTRIGGER)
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
		const int pageCount = std::max(1, static_cast<int>(s_bookPages.size()));
		if ((pad->pressed & (PSP_CTRL_LEFT | PSP_CTRL_LTRIGGER)) && s_session.bookSpread > 0)
		{
			--s_session.bookSpread;
			s_session.playSound(-1, "book page");
		}
		if ((pad->pressed & (PSP_CTRL_RIGHT | PSP_CTRL_RTRIGGER)) && s_session.bookSpread + 1 < pageCount)
		{
			++s_session.bookSpread;
			s_session.playSound(-1, "book page2");
		}
		if (pad->released & PSP_CTRL_CIRCLE)
		{
			const bool returnToInventory = s_session.bookFromItems && s_session.bookRef < 0;
			s_session.closeScreen();
			s_session.bookFromItems = false;
			s_bookText.clear();
			s_bookKey.clear();
			s_bookPages.clear();
			if (returnToInventory)
				s_session.screen = SCR_INVENTORY;
		}
		else if ((pad->released & PSP_CTRL_CROSS) && s_session.bookRef >= 0
			&& s_session.bookRef < static_cast<int>(s_session.w.refs.size())
			&& s_session.w.refs[s_session.bookRef].visible())
		{
			const int ref = s_session.bookRef;
			s_session.closeScreen();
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
				s_session.closeScreen();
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
			if (pad->pressed & PSP_CTRL_LEFT) s_session.previewSpin -= 0.22f;
			if (pad->pressed & PSP_CTRL_RIGHT) s_session.previewSpin += 0.22f;
		}
		if (count > 0 && (pad->pressed & PSP_CTRL_UP))
			s_chargenFocus = (s_chargenFocus + count - 1) % count;
		if (count > 0 && (pad->pressed & PSP_CTRL_DOWN))
			s_chargenFocus = (s_chargenFocus + 1) % count;
		if (s_session.screen == SCR_RACE && (pad->pressed & PSP_CTRL_SQUARE))
		{
			s_raceMode = (s_raceMode + 3) % 4;
			s_chargenFocus = 0;
		}
		if (s_session.screen == SCR_RACE && (pad->pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)))
		{
			s_session.w.stats.female = (pad->pressed & PSP_CTRL_RTRIGGER) != 0;
			s_session.w.stats.head.clear();
			s_session.w.stats.hair.clear();
			s_session.w.recomputeStats();
			s_chargenFocus = 0;
		}
		if ((pad->released & PSP_CTRL_CROSS) && count > 0)
			acceptChargenChoice(s_session);
		actions = PlayerInput{};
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
			}
			else if ((pad->released & PSP_CTRL_CROSS) && count > 0)
			{
				s_session.reloadPath = s_saveChoices[s_saveFocus].path;
				s_session.wantReload = true;
			}
		}
		else
		{
			if (pad->pressed & PSP_CTRL_UP)
				s_menuFocus = (s_menuFocus + 10) % 11;
			if (pad->pressed & PSP_CTRL_DOWN)
				s_menuFocus = (s_menuFocus + 1) % 11;
			if (pad->released & PSP_CTRL_CIRCLE)
				s_session.toggleGameMenu();
			else if (pad->released & PSP_CTRL_CROSS)
			{
				if (s_menuFocus == 0)
					s_session.toggleGameMenu();
				else if (s_menuFocus == 1)
				{
					if (s_session.restEnabled())
					{
						s_session.closeScreen();
						s_restFocus = 0;
						s_session.openRest(false);
					}
				}
				else if (s_menuFocus == 5)
				{
					s_session.openScreen(SCR_MAGIC);
					s_magicFocus = 0;
				}
				else if (s_menuFocus == 6)
				{
					s_session.openScreen(SCR_STATS);
					s_statsPage = 0;
				}
				else if (s_menuFocus == 7)
				{
					s_session.openScreen(SCR_MAP);
					s_mapCenterX = s_session.w.player.feet[0];
					s_mapCenterY = s_session.w.player.feet[1];
					const MapDef& map = s_session.w.game.map;
					const bool interior = s_session.w.current >= 0
						&& static_cast<size_t>(s_session.w.current) < s_session.w.cells.size()
						&& s_session.w.cells[s_session.w.current].interior;
					s_mapGlobal = !interior && !map.file.empty();
					s_mapHomeExtent = 12288.0f;
					if (s_mapGlobal)
					{
						s_mapCenterX = map.originX + map.width * map.unitsPerPixel * 0.5f;
						s_mapCenterY = map.originY + map.height * map.unitsPerPixel * 0.5f;
						s_mapHomeExtent = std::max(map.width * map.unitsPerPixel,
							map.height * map.unitsPerPixel * (480.0f / 272.0f)) * 1.05f;
					}
					else if (interior)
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
				else if (s_menuFocus == 8)
				{
					s_session.closeScreen();
					s_session.openScreen(SCR_JOURNAL);
					s_journalFocus = s_journalScroll = 0;
					s_journalTab = 0;
					s_journalListScroll = 0;
					s_journalTopicOpen = false;
					s_journalCurrent = -100;
					s_journalEntriesCacheKey.clear();
					s_journalLinkCacheEntry = -1;
				}
				else if (s_menuFocus == 9)
				{
					s_optionsTab = 0;
					s_optionsFocus = 0;
					s_session.openScreen(SCR_OPTIONS);
				}
				else if (s_menuFocus == 4)
				{
					s_saveChoices = savesList(s_dataRoot.c_str());
					s_saveFocus = 0;
					s_menuMode = 1;
				}
				else if (s_menuFocus == 3)
				{
					const std::string previousPath = s_ownedSavePath;
					const std::string newPath = saveNewPath();
					const bool allocated = !newPath.empty();
					if (allocated)
					{
						s_ownedSavePath = newPath;
						s_session.savePath = s_ownedSavePath.c_str();
					}
					const bool saved = allocated && s_session.savePath && *s_session.savePath && s_session.save();
					if (!saved)
					{
						s_ownedSavePath = previousPath;
						s_session.savePath = s_ownedSavePath.empty() ? nullptr : s_ownedSavePath.c_str();
					}
					s_menuNotice = !saved;
				}
				else if (s_menuFocus == 2 || s_menuFocus == 10)
				{
					if (!s_session.savePath || !*s_session.savePath)
					{
						s_ownedSavePath = saveNewPath();
						if (!s_ownedSavePath.empty())
							s_session.savePath = s_ownedSavePath.c_str();
					}
					const bool saved = s_session.savePath && *s_session.savePath && s_session.save();
					s_menuNotice = !saved;
					if (saved && s_menuFocus == 10)
						s_session.wantQuit = true;
				}
			}
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_OPTIONS)
	{
		const int count = pspOptionRows(s_optionsTab);
		if (pad->pressed & PSP_CTRL_LTRIGGER)
		{
			s_optionsTab = (s_optionsTab + 2) % 3;
			s_optionsFocus = std::min(s_optionsFocus, pspOptionRows(s_optionsTab) - 1);
		}
		else if (pad->pressed & PSP_CTRL_RTRIGGER)
		{
			s_optionsTab = (s_optionsTab + 1) % 3;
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
			s_session.closeScreen();
			s_session.openScreen(SCR_GAMEMENU);
		}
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
		if (pad->pressed & PSP_CTRL_LTRIGGER)
			s_statsPage = (s_statsPage + 3) % 4;
		if (pad->pressed & PSP_CTRL_RTRIGGER)
			s_statsPage = (s_statsPage + 1) % 4;
		else if (pad->released & PSP_CTRL_CIRCLE)
		{
			s_session.closeScreen();
			s_session.openScreen(SCR_GAMEMENU);
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_MAGIC)
	{
		const std::vector<std::string> choices = pspMagicChoices(s_session);
		const int count = static_cast<int>(choices.size());
		const bool lHeld = (pad->held & PSP_CTRL_LTRIGGER) != 0;
		const std::uint32_t directions = PSP_CTRL_UP | PSP_CTRL_RIGHT | PSP_CTRL_DOWN | PSP_CTRL_LEFT;
		const std::uint32_t pressedDirections = pad->pressed & directions;
		if (lHeld && pressedDirections && count > 0)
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
			s_session.closeScreen();
			s_session.openScreen(SCR_GAMEMENU);
		}
		else if (pad->released & PSP_CTRL_CIRCLE)
		{
			s_session.closeScreen();
			s_session.openScreen(SCR_GAMEMENU);
		}
		actions = PlayerInput{};
	}
	else if (s_session.screen == SCR_MAP)
	{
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
			s_session.closeScreen();
			s_session.openScreen(SCR_GAMEMENU);
		}
		actions = PlayerInput{};
	}
	s_dbgMoveX = actions.moveX;
	s_dbgMoveY = actions.moveY;
	s_dbgLookX = actions.lookX;
	s_dbgLookY = actions.lookY;
	s_session.update(actions, s_session.worldPaused() ? 0.0f : step);
	if (s_session.travelCell >= 0)
		s_session.finishTravel();
	if (s_session.wantReload)
	{
		const std::string path = s_session.reloadPath;
		restartSessionFromSave(path);
		if (!s_loaded)
			return 0;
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
		"transparent %.2f tail %.2f viewmodel %.2f ms; of the draws expand %.2f state %.2f, deform %.2f",
		rp[PSP_RP_SETUP] / n, rp[PSP_RP_CELL] / n, rp[PSP_RP_SHARED] / n, rp[PSP_RP_ACTORS] / n,
		rp[PSP_RP_DOORS] / n, rp[PSP_RP_EFFECTS] / n, rp[PSP_RP_TRANSPARENT] / n, rp[PSP_RP_TAIL] / n,
		rp[PSP_RP_VIEWMODEL] / n, rp[PSP_RP_EXPAND] / n, rp[PSP_RP_STATE] / n, rp[PSP_RP_DEFORM] / n);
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
	return s_loaded && s_session.wantQuit;}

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

extern "C" int pspCellRuntimeDraw(void)
{
	if (!s_loaded)
		return -1;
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
		// Keep the near plane close enough for doors and walls beside the player.
		// The GE depth buffer has 16 bits even with the 32-bit color buffer.
		draws = pspRenderCellBatches(world.here(), s_camera, 60.0f, 5.0f, 7168.0f, &world, preview, &s_session);
		if (draws >= 0 && !s_session.thirdPerson && !s_session.previewFace)
		{
			const int viewModelDraws = pspRenderViewModel(s_session.vm, world, s_camera);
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
			drawPspLevelUp();
		else if (s_session.screen == SCR_GAMEMENU)
			drawPspMenu();
		else if (!pspScreenImplemented(s_session.screen))
			drawPspUnsupportedScreen(s_session.screen);
		else
			drawPspHud(world);
	}
	return draws;
}

extern "C" void pspCellRuntimeShutdown(void)
{	if (s_loaded)
		s_session.shutdown();
	s_loaded = false;
	if (s_runtimeInitialized)
	{
		audioExit();
		pspRendererFreeWaterFrames();
		distantFree();
		deferredTexDelete(&s_worldMapTexture);
		for (PlatformTexture& texture : s_worldMapDetailTextures)
			deferredTexDelete(&texture);
		s_worldMapDetailTextures.clear();
		s_worldMapDetailState.clear();
		s_worldMapTried = false;
		linearRetire();
		s_runtimeInitialized = false;
	}
}
