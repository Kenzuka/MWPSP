#pragma once

#include "components/misc/types.hpp"
#include <string>
#include <unordered_map>
#include <vector>

// Morrowind's look for the menus (game.json "ui", tools/convert/uiassets.py). Everything is optional: what
// is missing is drawn plainly.
struct UiGlyph { u16 x, y, w, h; float advance, bearX, bearY; };
struct UiFontDef
{
	std::string file;
	int w = 0, h = 0;
	float line = 0.0f;
	std::unordered_map<u32, UiGlyph> glyphs;
};
struct UiPiece { u16 x, y, w, h; };
struct UiTextureFile { std::string file; int w = 0, h = 0; };
struct UiThemeDef
{
	// Item icons: iconSize squares, iconPage wide pages (files and their heights)
	int iconSize = 32, iconPage = 256;
	std::vector<std::pair<std::string, int>> iconPages;
	// Window frame pieces (menu_thin_border_top, ...) in one atlas
	std::string atlasFile;
	int atlasW = 0, atlasH = 0;
	std::unordered_map<std::string, UiPiece> pieces;
	// All original fonts (Magic Cards, Century Gothic regular/big, Daedric), by name
	std::unordered_map<std::string, UiFontDef> fonts;
	// Magic Cards font
	std::string fontFile;
	int fontW = 0, fontH = 0;
	float fontLine = 0.0f;
	std::unordered_map<u32, UiGlyph> glyphs;
	// Original menu button art (New, Load, Options, Credits, Exit, Return, Save) in one atlas
	std::string menuFile;
	int menuW = 0, menuH = 0;
	std::unordered_map<std::string, UiPiece> menuPieces;
	// Individual original menu/HUD textures (bars, scrollbars, target, compass, logo pieces) and icons\k pictures
	std::unordered_map<std::string, UiTextureFile> textures;
	std::unordered_map<std::string, UiTextureFile> keyIcons;
	// Morrowind.ini [Font Color], "normal" -> 0xAABBGGRR
	std::unordered_map<std::string, u32> colors;
};
