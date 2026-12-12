#include "mwgui/windowmanagerimp.hpp"

namespace
{
const char* const kAttributeKeys[8] = { "sattributestrength", "sattributeintelligence", "sattributewillpower",
	"sattributeagility", "sattributespeed", "sattributeendurance", "sattributepersonality", "sattributeluck" };
const char* const kAttributeFallback[8] = { "Strength", "Intelligence", "Willpower", "Agility", "Speed",
	"Endurance", "Personality", "Luck" };
const char* const kSkillKeys[27] = { "sskillblock", "sskillarmorer", "sskillmediumarmor", "sskillheavyarmor",
	"sskillbluntweapon", "sskilllongblade", "sskillaxe", "sskillspear", "sskillathletics", "sskillenchant",
	"sskilldestruction", "sskillalteration", "sskillillusion", "sskillconjuration", "sskillmysticism",
	"sskillrestoration", "sskillalchemy", "sskillunarmored", "sskillsecurity", "sskillsneak", "sskillacrobatics",
	"sskilllightarmor", "sskillshortblade", "sskillmarksman", "sskillmercantile", "sskillspeechcraft",
	"sskillhandtohand" };
const char* const kSpecializationKeys[3] = { "sspecializationcombat", "sspecializationmagic", "sspecializationstealth" };
}

std::string attrName(const World& world, int index)
{
	return index >= 0 && index < 8 ? world.game.gmst(kAttributeKeys[index], kAttributeFallback[index]) : "?";
}

std::string skillName(const World& world, int index)
{
	return index >= 0 && index < 27 ? world.game.gmst(kSkillKeys[index], kSkillKeys[index] + 6) : "?";
}

std::string specName(const World& world, int index)
{
	return index >= 0 && index < 3 ? world.game.gmst(kSpecializationKeys[index]) : "?";
}
