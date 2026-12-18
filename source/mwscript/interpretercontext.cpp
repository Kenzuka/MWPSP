// What the interpreter asks of the game (ScriptHost): message boxes, menus, greetings, notices
#include "mwbase/session.hpp"

#include <cmath>
#include <cstring>

#include "components/debug/log.hpp"

// Adapt controller instructions in the tutorial without changing the saved dialogue text.
static std::string forPlatform(std::string t)
{
#if defined(PSP)
	const char* const swap[][2] = {
		{ "Look up at the hatch and press the A button to open it. A activates objects and people you are looking at.",
		  "Look up at the hatch and press Cross to open it. Cross activates objects and people you are looking at." },
		{ "The LEFT THUMBSTICK moves you, and the RIGHT THUMBSTICK looks around.",
		  "Look and turn with the analog nub. Hold L to walk forward and R to walk backward." },
		{ "Press B to use your menus. When you are done with them, press B again to close them.",
		  "Press START to use your menus. Use the D-pad to move through a menu and Cross to choose. Press START again to close them." },
		{ "Press the WHITE button to use your journal and review what you've been told. You should probably check out Arrille's Tradehouse up on the left. You're on your own now. Good luck.",
		  "Open the Journal from your menus with START to review what you've been told. You should probably check out Arrille's Tradehouse up on the left. You're on your own now. Good luck." },
		{ "Press the WHITE button to use your journal", "Open the Journal from your menus with START" },
		{ "Press the X button to pull out your weapon. Once your weapon is readied, hold and release the RIGHT TRIGGER to swing it. The harder you swing it, the more damage it does, but the more fatigue you will drain.",
		  "Press Square to ready your weapon, then hold and release Cross to swing it. The harder you swing it, the more damage it does, but the more fatigue you will drain." },
		{ "Press the X button to pull out your weapon. Once your weapon is readied, hold and release the RIGHT TRIGGER to swing it.",
		  "Press Square to ready your weapon, then hold and release Cross to swing it." },
		{ "Equip the dagger by dropping it on your picture in your inventory menu.",
		  "Equip the dagger from your inventory menu." },
		{ "Like all menus, press B to use your new menu. The triggers cycle between menus. Press B again to exit your menus.",
		  "Use the D-pad to navigate the menu and Cross to choose. Press START to open or close your menus." },
		{ "Press Y to ready your Active Magic, then the RIGHT TRIGGER to cast.",
		  "Choose Active Magic in the Magic menu, then press Circle to cast it." },
		{ "Beds can be used to rest in public buildings. Press BLACK to rest when out in the wilderness.",
		  "Beds can be used to rest in public buildings. Press START, then choose Rest / Wait to rest when out in the wilderness." },
		{ "Press BLACK to rest", "Press START and choose Rest / Wait to rest" },
		{ "Press A to talk to the Captain. Select topics to ask about them. Don't try persuasion on him. If you're not good at it, he'll start to dislike you.",
		  "Press Cross to talk to the Captain. Choose topics to ask about them. Don't try persuasion on him. If you're not good at it, he'll start to dislike you." },
		{ "You should learn how to do combat. Pick up the dagger on the table by activating it with the A button.",
		  "You should learn how to do combat. Pick up the dagger on the table by pressing Cross on it." },
		{ "Then select 'Take' to pick them up.", "Choose Take and press Cross to pick them up." },
	};
#else
	// (GoldenEye keeps the Skyrim layout's buttons, and the stylus layout GoldenEye's. Classic is Morrowind's own Xbox
	// layout: its lines stay nearly as written, with the 3DS's names for the buttons)
	bool stylus = stylusLayout();
	bool classic = g_controlLayout == CONTROLS_CLASSIC, oldPad = classicOld();
	const char* swap[][2] = {
		{ "The LEFT THUMBSTICK moves you, and the RIGHT THUMBSTICK looks around.",
		  stylus ? "The Circle Pad moves you; slide the stylus on the bottom screen to look around."
			: g_controlLayout == CONTROLS_GOLDENEYE || oldPad
			? "The Circle Pad walks and turns; hold A and it aims instead, up and down too."
			: "The Circle Pad moves you, and the C-Stick looks around." },
		{ "Press B to use your menus. When you are done with them, press B again to close them.",
		  classic && !oldPad ? "Press B to use your menus. When you are done with them, press B again to close them."
			: "Tap the buttons on the bottom screen to use your menus (START for saves). Press B to close them." },
		{ "Press the WHITE button to use your journal", "Tap Journal on the bottom screen to use your journal" },
		{ "Press the X button to pull out your weapon. Once your weapon is readied, hold and release the RIGHT TRIGGER to swing it.",
		  stylus || g_controlLayout == CONTROLS_GOLDENEYE ? "Equip your weapon, then tap X to ready it, and hold and release R to swing it."
			: "Equip your weapon, then press X to ready it, and hold and release R to swing it." },
		{ "Equip the dagger by dropping it on your picture in your inventory menu.",
		  "Equip the dagger: tap Items on the bottom screen, then tap the dagger twice." },
		{ "Like all menus, press B to use your new menu. The triggers cycle between menus. Press B again to exit your menus.",
		  "Like all menus, tap it on the bottom screen; B closes it." },
		{ "Press Y to ready your Active Magic, then the RIGHT TRIGGER to cast.",
		  classic ? "Choose your Active Magic in the Magic menu, press Y to ready it, then R to cast."
			: "Choose your Active Magic in the Magic menu, then press L to cast it." },
		{ "Press BLACK to rest", classic && !oldPad ? "Press SELECT to rest" : oldPad ? "Tap Rest on the bottom screen to rest"
			: "Press START and choose Rest / Wait to rest" },
		{ "Then select 'Take' to pick them up.", "Then tap Take to pick them up." },
	};
#endif
	for (auto& s : swap)
	{
		size_t at = t.find(s[0]);
		if (at != std::string::npos)
			t.replace(at, strlen(s[0]), s[1]);
	}
	return t;
}

void Session::messageBox(const std::string& text0, const std::vector<std::string>& buttons)
{
	std::string text = forPlatform(text0);
	if (buttons.empty())
	{
		notify(text);
		return;
	}
	buttonPressed = -1;          // a new box: no answer yet
	messages.push_back({ text, buttons, true });
	logf("messagebox: %s", text.c_str());
}

int Session::takeButtonPressed()
{
	int b = buttonPressed;
	buttonPressed = -1;
	return b;
}

void Session::openMenu(ScriptMenu menu)
{
	pendingMenus.push_back(menu);
}

// ForceGreeting: the speaker opens the conversation, hostile or not (Dagoth Gares greets Nerevar before the
// fight) and without their OnActivate (that's the player's activation). A talk already open turns to the one greeting:
// OpenMW pushes the dialogue mode again and the window takes the new speaker (DialogueWindow::setPtr), and with no
// greeting of theirs it closes. Din, reaching Mehra Drora while the player talked with her, had his greeting dropped
// and The Man Who Spoke to Slaughterfish stayed at 50. (The talk left ends as at Goodbye: its persuasion's lasting part kept)
void Session::forceGreeting(int ref)
{
	if (ref < 0 || !w.active(ref))
		return;
	Ref& r = w.refs[ref];
	if (r.dead || !r.visible() || r.actor < 0)
		return;
	float dx = r.pos[0] - w.player.feet[0], dy = r.pos[1] - w.player.feet[1];
	float dz = r.pos[2] + 115.0f - (w.player.feet[2] + PLAYER_EYE_HEIGHT);
	w.player.yaw = atan2f(dx, dy);
	w.player.pitch = atan2f(dz, fmaxf(1.0f, sqrtf(dx * dx + dy * dy)));
	logf("dialogue: %s greets the player (ForceGreeting)", r.id.c_str());
	bool talking = dlg.open;
	if (talking)
		dialogueClose(dlg, w);
	if (dialogueStart(dlg, w, *this, ref))
	{
		wordsRevision = -1;
		openScreen(SCR_DIALOGUE);
	}
	else if (talking)
		closeScreen();
}

void Session::dialogueChoice(const std::vector<std::pair<std::string, int>>& choices)
{
	// each Choice adds to the ones already offered
	dlg.choices.insert(dlg.choices.end(), choices.begin(), choices.end());
	dlg.revision++;
}

void Session::dialogueGoodbye()
{
	dlg.goodbye = true;
	dlg.choices.clear();         // (OpenMW) Goodbye ends any choice
	dlg.revision++;
}

void Session::notify(const std::string& text)
{
	notes.push_back({ text, w.time + 5.0f });
	if (notes.size() > 4)
		notes.erase(notes.begin());
	logf("notify: %s", text.c_str());
}
