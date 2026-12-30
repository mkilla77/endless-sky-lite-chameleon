// ES-lite port, Stage 3d: what the game asks of the core around it. On the PC (QEMU, native) all of it does nothing.
#pragma once

#include <cstdint>
#include <string>

namespace PortCore {
	// True in a game that was continued on the core.
	bool Present();
	// The first thing to do there: card, keyboard, mouse, the room for pictures.
	void Start();
	// Once per logic step: hand on what keyboard and mouse have sent, and tell PortStick what the joysticks do.
	void Poll();
	// How many logic steps the next picture stands for: at least n, on the core as many as the processor needs to keep up with the
	// clock (PortPace.h). StepsDone(): between the steps and the drawing of a picture.
	void StepsDone();
	int StepsForPicture(int n);
	// F3: pictures per second and processor time, in the corner.
	extern bool showSpeed;
	void DrawSpeed();
	// Load the finished game memory again and start it. These bytes live on: Kept() gives them back (empty after power-on).
	// "why" goes along as it is, for the log.
	[[noreturn]] void Restart(const std::string &keep, const char *why = "");
	std::string Kept();
	// Write this into the card's file for saved games and read it back. Returns why it did not work; then the save before it is still good.
	const char *ToCard(const std::string &block);
	// The core's clock in microseconds.
	uint32_t Micros();
	// Leave the game for good: the Chameleon starts its own C64 core (flash slot 0) again. All that is in memory is gone.
	[[noreturn]] void Leave();
	// Not while a script presses keys by chance: then "Quit" leads to the title menu.
	extern bool mayLeave;
}
