#pragma once

#include <Windows.h>

// filled by R_SetWndParms (0x5D97D0), consumed by R_CreateWindow (0x5D95D0)
// and then by the D3D device creation (0x5D94B0)
struct GfxWindowParms
{
	HWND hwnd;
	int hz;
	bool fullscreen;
	int x;
	int y;
	int sceneWidth;
	int sceneHeight;
	int displayWidth;
	int displayHeight;
	int aaSamples;
};
static_assert(offsetof(GfxWindowParms, fullscreen) == 0x08);
static_assert(offsetof(GfxWindowParms, x) == 0x0C);
static_assert(offsetof(GfxWindowParms, displayWidth) == 0x1C);
static_assert(offsetof(GfxWindowParms, aaSamples) == 0x24);

// replaces R_CreateWindow (0x5D95D0), which takes GfxWindowParms* in esi
void R_CreateWindowASM();
