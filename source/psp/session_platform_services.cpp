#include "mwbase/session.hpp"

#include <algorithm>
#include <cstdlib>

#include "components/debug/log.hpp"
#include "mwsound/soundmanagerimp.hpp"

void Session::useSkill(int skill, int use, float amount)
{
	PlayerStats& stats = w.stats;
	if (skill < 0 || skill >= 27 || skill >= static_cast<int>(w.game.skills.size())
		|| stats.skills[skill] >= 100 || !w.playerClass())
		return;
	stats.skillProgress[skill] += w.game.skills[skill].use[use & 3] * amount;
	if (stats.skillProgress[skill] < skillNeed(skill))
		return;
	stats.skillProgress[skill] = 0.0f;
	raiseSkill(skill);
}

bool Session::playMovie(const std::string& name)
{
	monitorOnce("psp-movie-unavailable", "movie playback is unavailable on the PSP renderer: %s", name.c_str());
	return false;
}

bool Session::centerOnCell(const std::string& name)
{
	monitorOnce("psp-console-coc-unavailable", "console cell teleport is unavailable on PSP: %s", name.c_str());
	return false;
}

bool Session::centerOnExterior(int x, int y)
{
	const int cell = w.gridCell(x, y);
	if (cell < 0)
		return false;
	travelCell = cell;
	travelPos[0] = (x + 0.5f) * 8192.0f;
	travelPos[1] = (y + 0.5f) * 8192.0f;
	travelPos[2] = 0.0f;
	travelYaw = 0.0f;
	travelToSpawn = true;
	return true;
}

void Session::updateWeatherEffects(float dt)
{
	const bool outside = w.current >= 0 && w.cells[w.current].underSky() && !w.game.weatherTypes.empty();
	const int weather = w.weatherShown();
	std::string wanted;
	if (outside && weather < static_cast<int>(w.game.weatherTypes.size()))
	{
		wanted = w.game.weatherTypes[weather].sound;
		if (!wanted.empty() && !w.game.sounds.count(wanted))
			wanted = w.game.sounds.count("ashstorm") && (weather == WEATHER_BLIGHT || weather == WEATHER_ASH) ? "ashstorm" : "";
	}
	if (wanted != weatherSound || (weatherChannel >= 0 && !audioPlaying(weatherChannel)))
	{
		if (weatherChannel >= 0)
			audioStop(weatherChannel);
		weatherChannel = -1;
		weatherSound = wanted;
		auto sound = w.game.sounds.find(wanted);
		if (sound != w.game.sounds.end())
			weatherChannel = audioPlay(sound->second.file, sound->second.volume * 0.7f, 0.0f, true);
	}
	precipDt += dt;
	if (outside && weather == WEATHER_THUNDER && (thunderIn -= dt) <= 0.0f)
	{
		thunderIn = 8.0f + std::rand() % 20;
		playSound(-1, "thunder" + std::to_string(std::rand() % 4));
		fade = std::max(fade, 0.0f);
	}
}

void Session::updateSky()
{
	// (the PSP renderer computes and draws the dynamic sun, moons, stars and weather clouds each frame in drawSky)
}

void Session::updateLights()
{
	// The PSP renderer computes the player's carried light and Night Eye directly from World/Session state each frame
	// (source/psp/cell_renderer.cpp) and relights nearby cached geometry. Per-actor lamp/torch tints on actor meshes are
	// still not applied by the PSP fixed-function path.
	monitorOnce("psp-actor-dynamic-lighting-unavailable",
		"PSP renderer applies carried light and Night Eye to cell geometry; per-actor lamp/torch mesh tinting is not yet applied");
}

void DevConsole::print(const std::string& text, bool error)
{
	size_t start = 0;
	while (start <= text.size())
	{
		const size_t newline = text.find('\n', start);
		std::string line = text.substr(start, newline == std::string::npos ? std::string::npos : newline - start);
		logf("console: %s%s", error ? "(error) " : "", line.c_str());
		lines.push_back({ line, error });
		if (newline == std::string::npos)
			break;
		start = newline + 1;
	}
	if (static_cast<int>(lines.size()) > kMaxLines)
	{
		const size_t drop = lines.size() - kMaxLines;
		lines.erase(lines.begin(), lines.begin() + drop);
		runStart = runStart > drop ? runStart - drop : 0;
	}
}
