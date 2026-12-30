/* GameWindow.cpp (ES-lite port)
No window: a fixed logical screen of 1024x768 (ES's UI size; the core scales it
to 800x600). Based on source/GameWindow.h of Endless Sky v0.11.4
(GPL-3.0-or-later); this file is under the same licence.
*/

#include "GameWindow.h"

#include "Screen.h"

#include <cstdio>
#include <cstdlib>

using namespace std;

namespace {
	int width = 1024;
	int height = 768;
}

string GameWindow::SDLVersions() { return "none (ES-lite port)"; }
bool GameWindow::Init(bool) { AdjustViewport(true); return true; }
void GameWindow::Quit() {}
void GameWindow::Step() {}
void GameWindow::AdjustViewport(bool noResizeEvent) { Screen::SetRaw(width, height, noResizeEvent); }
bool GameWindow::SetVSync(Preferences::VSync) { return true; }
int GameWindow::Width() { return width; }
int GameWindow::Height() { return height; }
int GameWindow::DrawWidth() { return width; }
int GameWindow::DrawHeight() { return height; }
bool GameWindow::IsInFocus() { return true; }
bool GameWindow::IsMaximized() { return false; }
bool GameWindow::IsFullscreen() { return true; }
void GameWindow::ToggleFullscreen() {}
void GameWindow::ToggleBlockScreenSaver() {}

void GameWindow::ExitWithError(const string &message, bool)
{
	fprintf(stderr, "ExitWithError: %s\n", message.c_str());
	exit(1);
}
