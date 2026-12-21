#include "mwbase/session.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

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
	// (the carried light and Night Eye are read from World/Session state by source/psp/cell_renderer.cpp; here the
	// per-actor lamps/other people's torches are collected every fourth frame, as the shared 3DS lightmanager does)
	static unsigned tick;
	if ((tick++ & 3) != 0)
		return;
	struct Lamp { float pos[3]; float radius; float rgb[3]; int holder; };
	static std::vector<Lamp> lamps;
	lamps.clear();
	for (LoadedCell* l : w.loaded)
		for (int i : l->lightRefs)
		{
			const Ref& r = w.refs[i];
			if (!r.visible() || !r.obj)
				continue;
			const float sign = (r.obj->flags & 4) ? -1.0f : 1.0f;      // (LHDT 0x4: a negative light)
			const Lamp L = { { r.pos[0], r.pos[1], r.pos[2] }, static_cast<float>(r.obj->lightRadius),
				{ sign * r.obj->lightColor[0] / 255.0f, sign * r.obj->lightColor[1] / 255.0f,
					sign * r.obj->lightColor[2] / 255.0f }, -1 };
			lamps.push_back(L);
		}
	w.forLoadedActors([&](int i) {
		const Actor* a = w.actorOf(i);
		if (!a || !a->torchOut)
			return;
		const Ref& r = w.refs[i];
		if (const Object* o = w.game.carriedLight(r.obj ? r.obj : w.game.object(r.id)))
		{
			const Lamp L = { { r.pos[0], r.pos[1], r.pos[2] + 100.0f }, static_cast<float>(o->lightRadius),
				{ o->lightColor[0] / 255.0f, o->lightColor[1] / 255.0f, o->lightColor[2] / 255.0f }, i };
			lamps.push_back(L);
		}
	});
	constexpr float kLightBounds = 1.65f;
	auto lightAt = [&](int i) {
		Actor* a = w.actorOf(i);
		if (!a)
			return;
		const Ref& r = w.refs[i];
		const float at[3] = { r.pos[0], r.pos[1], r.pos[2] + 64.0f };
		float sum[3] = { 0.0f, 0.0f, 0.0f };
		for (const Lamp& L : lamps)
		{
			if (L.holder == i)
				continue;
			float d2 = 0.0f;
			for (int k = 0; k < 3; ++k)
				d2 += (L.pos[k] - at[k]) * (L.pos[k] - at[k]);
			const float bounds = kLightBounds * L.radius;
			if (d2 >= bounds * bounds)
				continue;
			const float d = fmaxf(sqrtf(d2), 1.0f), x = fminf(fmaxf((d / bounds - 0.75f) / 0.25f, 0.0f), 1.0f);
			const float f = (L.radius / (3.0f * d)) * (1.0f - x * x) * (1.0f - x * x) * (1.0f / 3.14159265f) * 128.0f;
			for (int k = 0; k < 3; ++k)
				sum[k] += f * L.rgb[k];
		}
		for (int k = 0; k < 3; ++k)
			a->lampNow[k] = fminf(fmaxf(sum[k], 0.0f), 255.0f);
	};
	w.forLoadedActors(lightAt);
	for (LoadedCell* l : w.loaded)
		for (const Actor& a : l->actors.actors)
			if (a.ref >= 0 && a.ref < static_cast<int>(w.refs.size()) && w.refs[a.ref].actor < 0)
				lightAt(a.ref);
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
