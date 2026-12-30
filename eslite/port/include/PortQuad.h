// ES-lite: one sprite of a BatchDrawList. ES writes six vertices of six floats for it, which
// repeat these nine values.
#pragma once

struct PortQuad {
	// Top left, top right and bottom left corner in pixels; the texture's bottom edge
	// (1 - clip); the animation frame; the alpha value.
	float left, top, rightX, rightY, bottomX, bottomY, edge, frame, alpha;
};
