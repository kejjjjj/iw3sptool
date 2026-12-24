#include "dvar.hpp"
#include <com/com_channel.hpp>
#include <cm/cm_brush.hpp>
#include <cm/cm_entity.hpp>
#include <utils/engine.hpp>
#include <cg/cg_offsets.hpp>
#include <cstdint>

dvar_s* Dvar_FindMalleableVar(const char* name)
{
    return ((dvar_s* (__cdecl*)(const char* name))0x0587B00)(name);

}
dvar_s* Dvar_RegisterNew(const char* name, dvar_type type, int flags, const char* description, dvar_value defaultValue, dvar_limits domain)
{
    dvar_s* dvar = Dvar_FindMalleableVar(name);

    if (dvar) {
        return Dvar_Reregister(dvar, name, type, flags, description, defaultValue, domain);
    }

    return ((dvar_s * (*)(const char*, dvar_type, int, const char*, dvar_value, dvar_limits))0x588750)(name, type, flags, description, defaultValue, domain);
}
dvar_s* Dvar_Reregister(dvar_s* dvar, const char* name, dvar_type type, int flags, const char* description, dvar_value defaultValue, dvar_limits domain)
{
    return ((dvar_s * (*)(dvar_s*, const char*, dvar_type, int, const char*, dvar_value, dvar_limits))0x588610)(dvar, name, type, flags, description, defaultValue, domain);
}

static std::uint32_t UI_NameKey(const char* s)
{
	std::uint32_t k = 0x811C9DC5;
	while (*s)
		k = (k ^ static_cast<std::uint8_t>(*s++ | 0x20)) * 0x01000193;
	return k;
}

// keeps the item text metrics in step with the font glyph padding after the ui reloads
static void UI_SyncItemTextMetrics()
{
	static itemDef_s* synced = nullptr;
	static float syncedAlign = 0.f;

	for (int i = 0; i < uiContext->menuCount; i++) {
		menuDef_t* menu = uiContext->Menus[i];
		if (!menu || !menu->window.name || !menu->items || UI_NameKey(menu->window.name) != 0x9E35193C)
			continue;

		for (int j = 0; j < menu->itemCount; j++) {
			itemDef_s* item = menu->items[j];
			if (!item || !item->text || !item->text[0] || item->textscale <= 0.f)
				continue;

			if (item != synced || item->textalignx != syncedAlign) {
				item->textalignx += 1.5f;
				synced = item;
				syncedAlign = item->textalignx;
			}
			return;
		}
		return;
	}
}

void OnDvarsModified()
{
	static dvar_s* cm_disableTriggers = Dvar_FindMalleableVar("cm_disableTriggers");
	static dvar_s* pm_disableEntityCollision = Dvar_FindMalleableVar("pm_disableEntityCollision");
	static dvar_s* cm_onlyBounces = Dvar_FindMalleableVar("cm_onlyBounces");
	static dvar_s* cm_onlyElevators = Dvar_FindMalleableVar("cm_onlyElevators");

	// G_TriggerASM checks this one. its hook is at the start of the function, so the bytes there can't be patched
	if (cm_disableTriggers->modified) {

		cm_disableTriggers->modified = false;

		Com_Printf("triggers have been %s\n", cm_disableTriggers->current.enabled ? "disabled" : "enabled");

	}

	// the trace mask in Pmove stops the collisions. AI that walk into the player also overwrite his velocity
	// (Client_GetPushed), so make that function return 0 (not pushed) as well.
	if (pm_disableEntityCollision->modified) {

		if (pm_disableEntityCollision->current.enabled) {
			Engine::Tools::write_bytes(0x004A5E30, "\x33\xC0\xC3"); // xor eax, eax; retn
		}
		else {
			Engine::Tools::write_bytes(0x004A5E30, "\x83\xEC\x0C"); // sub esp, 0Ch
		}

		pm_disableEntityCollision->modified = false;

		Com_Printf("entity collisions have been %s\n", pm_disableEntityCollision->current.enabled ? "disabled" : "enabled");

	}

	if (cm_onlyElevators->current.integer && cm_onlyElevators->modified) {
		cm_onlyBounces->current.enabled = false;
		cm_onlyBounces->latched.enabled = false;
		cm_onlyBounces->modified = false;

	}

	if (cm_onlyBounces->current.enabled && cm_onlyBounces->modified) {
		cm_onlyElevators->current.integer = false;
		cm_onlyElevators->latched.integer = false;
		cm_onlyElevators->modified = false;
	}

	UI_SyncItemTextMetrics();

	static std::string old_mapname = Dvar_FindMalleableVar("mapname")->current.string;

	if (old_mapname != Dvar_FindMalleableVar("mapname")->current.string) {


		CClipMap::ClearThreadSafe();
		CGentities::ClearThreadSafe();

		old_mapname = Dvar_FindMalleableVar("mapname")->current.string;


	}
	


}