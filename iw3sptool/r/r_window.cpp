#include "r_window.hpp"

#include "dvar/dvar.hpp"
#include "utils/hook.hpp"
#include <com/com_channel.hpp>

// returns -1 when the game's own R_CreateWindow should run,
// otherwise 1 on success / 0 on failure (same as the original's return value)
static int __cdecl R_CreateBorderlessWindow(GfxWindowParms* wnd)
{
	const dvar_s* r_borderless = Dvar_FindMalleableVar("r_borderless");

	// borderless only applies on top of windowed mode (r_fullscreen 0)
	if (!r_borderless || !r_borderless->current.enabled || wnd->fullscreen)
		return -1;

	// vid_xpos / vid_ypos decide which monitor the window goes to
	MONITORINFO mi{};
	mi.cbSize = sizeof(mi);

	const HMONITOR monitor = MonitorFromPoint(POINT{ wnd->x, wnd->y }, MONITOR_DEFAULTTOPRIMARY);
	if (!GetMonitorInfoA(monitor, &mi))
		return -1;

	const RECT& rc = mi.rcMonitor;

	// cover the whole monitor at its native resolution;
	// the device created after this uses these sizes for the backbuffer
	wnd->x = rc.left;
	wnd->y = rc.top;
	wnd->displayWidth = wnd->sceneWidth = rc.right - rc.left;
	wnd->displayHeight = wnd->sceneHeight = rc.bottom - rc.top;

	Com_Printf("Attempting %i x %i borderless window at (%i, %i)\n", wnd->displayWidth, wnd->displayHeight, wnd->x, wnd->y);

	wnd->hwnd = CreateWindowExA(0, "CoD4", "Call of Duty 4", WS_POPUP,
		wnd->x, wnd->y, wnd->displayWidth, wnd->displayHeight,
		nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);

	if (!wnd->hwnd) {
		Com_Printf("Couldn't create a window.\n");
		return 0;
	}

	Com_Printf("Game window successfully created.\n");
	return 1;
}

static DWORD __cdecl R_GetCreateWindowOriginal()
{
	static const DWORD original = reinterpret_cast<DWORD>(
		hooktable::find<void>(HOOK_PREFIX("R_CreateWindowASM"))->get_jmp());

	return original;
}

__declspec(naked) void R_CreateWindowASM()
{
	__asm
	{
		push esi;
		call R_CreateBorderlessWindow;
		add esp, 4;

		cmp eax, -1;
		je call_original;
		retn;

	call_original:
		call R_GetCreateWindowOriginal; // cdecl, esi is preserved
		jmp eax; // esi still holds the GfxWindowParms*
	}
}
