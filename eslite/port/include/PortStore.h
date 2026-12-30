// ES-lite port, Stage 3d: the pictures that are in the core's memory. They come from the card (ESLITE/ART.PAK) when they are first
// needed, in the background, and stay until their room is needed. While one is missing it is not drawn.
#pragma once

#include "PortArt.h"

namespace PortStore {
	// Only in a game that was continued on the core, after Open.
	bool Active();
	// The room for pictures: what lies between the game's heap and "top". Returns an error text or null.
	const char *Open(const char *path, uint32_t top);
	// The address of the pixels, 0 while they are not there: then they will be fetched. The palette lies 1024 bytes below, the head 1536.
	uint32_t Get(const PortArt::Entry *entry);
	// The same without a picture that needs it now: something to fetch when there is nothing more urgent.
	void Want(const PortArt::Entry *entry);
	// Again and again: takes care of the transfer from the card.
	void Poll();
	// Wait for the end of the transfer: somebody else needs the card.
	void Settle();
	// A list of drawing commands is complete: what it uses must stay for the next two.
	void Frame();
	// The heap wants the memory up to here.
	bool GiveWay(uint32_t end);
	// What the player has to know while the card does not answer, or null.
	const char *Trouble();
	extern uint32_t loaded, loadedBytes, evicted, errors, inUse;
}
