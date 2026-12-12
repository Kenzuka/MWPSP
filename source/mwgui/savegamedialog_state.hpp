#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "mwgui/uistate.hpp"

struct SaveInfo
{
	std::string path;
	std::string title;
	std::string detail;
	std::string name, place;
	int level = 0;
	std::uint64_t time = 0;
	std::uint32_t order = 0;
	bool autosave = false, bundled = false;
};

struct SaveFilter
{
	std::string name;
	bool picking = false;
	UiList list;
};
