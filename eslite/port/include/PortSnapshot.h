// ES-lite port: the loaded game as a file (Stage 2b for the simulation, Stage 3d for the SD card).
#pragma once

namespace PortSnapshot {
	// Write all of memory and a place to continue from. The program that reads the file continues with longjmp;
	// this run goes on too. Format: "SNAP", gp, context, longjmp, heap end, region count; then address, size and bytes of each region.
	// Returns true in the copy that was continued. Does nothing on the PC build.
	bool Save(const char *path);
}
