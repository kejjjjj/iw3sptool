#include "tas_timer.hpp"

#include "cg/cg_offsets.hpp"
#include "cl/cl_main.hpp"
#include "com/com_channel.hpp"
#include "dvar/dvar.hpp"
#include "r/r_drawtools.hpp"
#include "scr/scr.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {
	struct Split {
		int entity;
		int time;
		std::string name;
	};

	// triggers fire on the server's side, the drawing is on the client's
	std::mutex guard;
	std::vector<Split> splits;
	std::int32_t baseTime = 0, startTime = 0, endTime = 0;
	bool active = false, running = false, levelEnded = false;

	std::string FormatTime(int ms) {
		char buff[32];
		sprintf_s(buff, "%i:%02i.%03i", ms / 60000, ms / 1000 % 60, ms % 1000);
		return buff;
	}

	// _endmission.gsc sets this dvar when the mission is over
	bool LevelEnded() {
		const dvar_s* dvar = Dvar_FindMalleableVar("ui_nextMission");
		if (!dvar)
			return false;
		if (dvar->type == dvar_type::string)
			return dvar->current.string && dvar->current.string[0] == '1';
		return dvar->type == dvar_type::boolean ? dvar->current.enabled : dvar->current.integer == 1;
	}

	// digits count as zeros, so that the text stays still while the time runs
	float TextWidth(const std::string& text, float scale) {
		const Font_s* font = R_RegisterFont("fonts/bigdevFont");
		int width = 0;

		for (const char c : text) {
			const int glyph = (c >= '0' && c <= '9' ? '0' : c) - ' ';
			if (font && glyph >= 0 && glyph < font->glyphCount)
				width += static_cast<unsigned char>(font->glyphs[glyph].dx);
		}

		return width * scale;
	}

	void DrawRightAligned(const std::string& text, float y, float xScale, float yScale, vec4_t color) {
		vec4_t glow = { 0,0,0,0 };
		R_DrawTextWithEffects(text, "fonts/bigdevFont", 630.f - TextWidth(text, xScale), y, xScale, yScale, 0, color, 3, glow);
	}
}

void TAS::Timer::Start(std::int32_t base, std::int32_t firstInputTime)
{
	std::lock_guard lock(guard);

	splits.clear();
	baseTime = base;
	startTime = firstInputTime;
	active = running = true;
	levelEnded = LevelEnded();
}

void TAS::Timer::Draw()
{
	static dvar_s* tas_timer = Dvar_FindMalleableVar("tas_timer");

	std::lock_guard lock(guard);

	if (!active)
		return;

	const std::int32_t now = predictedPlayerState->commandTime;

	// a save or another level was loaded
	if (now < baseTime - 1000) {
		active = running = false;
		return;
	}

	if (running) {
		endTime = std::max(0, now - startTime);

		if (LevelEnded() != levelEnded) {
			levelEnded = !levelEnded;
			if (levelEnded) {
				running = false;
				if (tas_timer->current.integer)
					Com_Printf(CON_CHANNEL_CONSOLEONLY, "^2TAS timer: %s level ended\n", FormatTime(endTime).c_str());
			}
		}
	}

	if (!tas_timer->current.integer)
		return;

	vec4_t white = { 1,1,1,1 }, green = { 0.4f,1,0.4f,1 }, grey = { 0.85f,0.85f,0.85f,0.9f };
	DrawRightAligned(FormatTime(endTime), 40.f, 0.6f, 0.8f, running ? white : green);

	if (tas_timer->current.integer < 2)
		return;

	constexpr size_t maxLines = 6;
	float y = 56.f;

	for (size_t i = splits.size() > maxLines ? splits.size() - maxLines : 0; i < splits.size(); ++i, y += 12.f)
		DrawRightAligned(splits[i].name + "  " + FormatTime(splits[i].time), y, 0.3f, 0.4f, grey);
}

void TAS::Timer::DrawVelocity()
{
	static dvar_s* tas_velocity = Dvar_FindMalleableVar("tas_velocity");

	if (!tas_velocity->current.enabled || !g_playback_script || !g_playback_script->Active())
		return;

	constexpr float xScale = 0.75f;
	const std::string text = std::to_string(std::lround(fvec2(predictedPlayerState->velocity).mag()));
	vec4_t white = { 1,1,1,1 }, glow = { 0,0,0,0 };

	// between the crosshair and the subtitles
	R_DrawTextWithEffects(text, "fonts/bigdevFont", 320.f - TextWidth(text, xScale) / 2.f, 320.f, xScale, 1.f, 0, white, 3, glow);
}

// every trigger goes through here when it fires. returns false if it shouldn't.
static bool G_Trigger(const gentity_s* trigger, const gentity_s* activator)
{
	static dvar_s* cm_disableTriggers = Dvar_FindMalleableVar("cm_disableTriggers");
	static dvar_s* tas_timer = Dvar_FindMalleableVar("tas_timer");
	static dvar_s* tas_timerEnd = Dvar_FindMalleableVar("tas_timerEnd");

	if (cm_disableTriggers->current.enabled)
		return false;

	if (!trigger || !activator || !activator->client)
		return true;

	std::lock_guard lock(guard);
	const int entity = trigger->s.number, time = ps_loc->commandTime - startTime;

	if (!running || time < 0 || std::ranges::any_of(splits, [&](const Split& split) { return split.entity == entity; }))
		return true;

	const char* targetname = trigger->targetname ? Scr_GetString(trigger->targetname) : nullptr;
	const std::string name = targetname && *targetname ? targetname : "trigger " + std::to_string(entity);

	splits.push_back({ entity, time, name });

	// the screen only has room for the last few
	if (tas_timer->current.integer == 2)
		Com_Printf(CON_CHANNEL_CONSOLEONLY, "TAS timer: %s %s\n", FormatTime(time).c_str(), name.c_str());

	const char* last = tas_timerEnd->current.string;
	if (last && *last && !_stricmp(last, name.c_str())) {
		endTime = time;
		running = false;
	}

	return true;
}

// the trigger is in esi and the entity that touched it in edx
__declspec(naked) void G_TriggerASM()
{
	static DWORD _jmp = 0x4EBDA8;
	__asm
	{
		pushad;
		push edx;
		push esi;
		call G_Trigger;
		add esp, 0x8;
		test al, al;
		popad;
		jz blocked;
		push ecx;
		cmp dword ptr ds:[0x1264998], 0;
		jmp _jmp;
	blocked:
		retn;
	}
}
