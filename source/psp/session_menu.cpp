#include "mwbase/session.hpp"

// PSP's native menu renderer lives in cell_runtime.cpp. This keeps the inherited
// Session transition available without linking the Citro2D implementation file.
void Session::toggleGameMenu()
{
	if (screen == SCR_GAMEMENU)
		closeScreen();
	else if (screen == SCR_NONE && messages.empty() && !dlg.open && !wantName)
	{
		openScreen(SCR_GAMEMENU);
		playSound(-1, "Menu Click");
	}
}
