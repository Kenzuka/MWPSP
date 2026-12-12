#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "components/misc/types.hpp"

// Per-frame input and persistent widget state. Kept free of renderer and device headers so
// Session's gameplay state can be compiled independently of the active UI backend.
struct UiInput
{
	u32 down, held, up;
	bool touching;
	bool tapped;
	int touchX, touchY, tapX, tapY;
	int dragDX, dragDY;
	float stickY;
	float stickX = 0.0f;
	float dt;
	bool repeat = false;
};

struct UiList
{
	float scroll = 0.0f;
	int selected = 0;
	int shownSel = -1;
	int marqueeRow = -1;
	float marqueeTime = 0.0f;
};

enum { UIGRID_EQUIPPED = 1, UIGRID_MAGIC = 2, UIGRID_DIM = 4 };
struct UiGridItem { int icon; int count; u32 flags; std::string label; };
struct UiGrid { float scroll = 0.0f; int selected = 0; };
struct UiScroll { float scroll = 0.0f; };
struct UiLink { size_t begin, end; int id; };
struct UiLinkWord { std::string text; float x, y, w; int link; };
struct UiLinkText { UiScroll scroll; long revision = -1; float height = 0.0f; std::vector<UiLinkWord> words; int sel = -1; };
struct UiPicture { std::string file; int w = 0, h = 0; };
struct UiPageBlock { std::string text; UiPicture pic; float y = 0.0f, h = 0.0f, pw = 0.0f; bool center = false; };
typedef std::vector<UiPageBlock> UiPage;
