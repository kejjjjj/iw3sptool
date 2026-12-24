#include <cg/cg_offsets.hpp>
#include <cg/cg_local.hpp>
#include "cm/cm_brush.hpp"
#include <utils/functions.hpp>
#include "utils/hook.hpp"
#include "com/com_channel.hpp"
#include "cl_main.hpp"
#include "tas/playerstate_trace.hpp"
#include "dvar/dvar.hpp"

void CL_Disconnect()
{
	TAS::Trace::Finish();

	CClipMap::ClearThreadSafe();
	CGentities::ClearThreadSafe();

	return ((void(*)())0x444F10)();

}
void Map_Restart_f()
{
	TAS::Trace::Finish();

	CClipMap::ClearThreadSafe();
	CGentities::ClearThreadSafe();

	return engine_call<void>(0x005C4E30, 1);

}
void Fast_Restart_f()
{
	TAS::Trace::Finish();

	CClipMap::ClearThreadSafe();
	CGentities::ClearThreadSafe();

	return engine_call<void>(0x005C4E30, 0);

}

#include "tas/tas.hpp"
#include "tas/json_helpers.hpp"
#include "fs_utilities.hpp"

void LoadTasScript_f()
{
	int num_args = cmd_args->argc[cmd_args->nesting];
	if (num_args < 2) {
		Com_Printf(CON_CHANNEL_CONSOLEONLY, "Usage: tas_load <filename>\n");
		return;
	}

	const char* filename = *(cmd_args->argv[cmd_args->nesting] + 1);
	try {

		TAS::Script script = TAS::LoadScript(fs::exe_path() + "\\iw3sptool\\tas\\" + filename + ".json");
		std::vector<TAS::CompiledCommand> commands = TAS::Compile(script);

		TAS::Trace::SetName(filename);
		g_playback_script = TAS::Player{ TAS::PlaybackScript{ std::move(script.header), std::move(commands) } };
		g_playback_script->Predict();
	}
	catch (const std::exception& e) {
		Com_Printf("^1Error loading script: %s\n", e.what());
	}
}
void StartTasScript_f() {
	if (!g_playback_script || g_playback_script->Active()) {
		Com_Printf("No active TAS script to start.\n");
		return;
	}

	g_playback_script->Start();
}
#include "cg/cg_angles.hpp"
#include <optional>

static void CL_SetMaxFps(dvar_s* com_maxfps, int fps)
{
	if (com_maxfps->current.integer == fps)
		return;

	com_maxfps->current.integer = fps;
	com_maxfps->latched.integer = fps;
	com_maxfps->modified = true;
}

void CL_CreateNewCommands() {
	TAS::Trace::Poll();

	if (g_playback_script && g_playback_script->Active()) {
		g_playback_script->Update();
		return;
	}

	hooktable::find<void>(HOOK_PREFIX(__func__))->call();

	std::int32_t& cmdNumber = *reinterpret_cast<std::int32_t*>(0x869534);
	usercmd_s* cmds = reinterpret_cast<usercmd_s*>(8816436);
	auto& cmd = cmds[(cmdNumber)&CMD_MASK];

	// tas_strafebot: 0 = disabled, 1 = any strafe keys, 2 = only W+A / W+D strafes
	const auto strafebot = Dvar_FindMalleableVar("tas_strafebot");
	const int strafebotMode = strafebot ? strafebot->current.integer : 0;
	const bool forwardStrafe = cmd.forwardmove > 0 && cmd.rightmove != 0;

	const bool strafebotActive = strafebotMode == 1 || (strafebotMode == 2 && forwardStrafe);
	pmove_t* pm = (pmove_t*)0x7FDE88;

	if (strafebotActive) {
		// the exact int16 yaw the search picked. CL_SetPlayerYaw added ANGLE2SHORT(target - current), which
		// truncates towards zero: right turns (W+D, the yaw going down) landed one step off, and with
		// pm_multiplayer's snapping the gain often lives in a few steps, so W+D strafes lost most of it.
		if (const auto yaw = TAS::Player::GetOptYawShort(pm, &cmd, predictedPlayerState, 1000 / *reinterpret_cast<int32_t*>(0x815ECC))) {
			cmd.angles[YAW] = *yaw;
		}
	}

	// tas_strafebotFps: while airborne with the strafebot steering, pick the frametime that gains the most
	// speed per millisecond (MP strafe assist, matters a lot with pm_multiplayer's vector snapping).
	// This frame's command already has its frametime, so the choice goes into com_maxfps for the next frame.
	// On the ground / with the strafebot idle, the player's own com_maxfps comes back.
	static std::optional<int> s_userMaxFps; // com_maxfps before the strafebot started switching it
	dvar_s* com_maxfps = Dvar_FindMalleableVar("com_maxfps");
	const auto strafebotFps = Dvar_FindMalleableVar("tas_strafebotFps");
	bool switchedFps = false;

	static int s_requestedMsec = 0; // the frametime asked for last frame (0 = none)
	const std::int32_t msecNow = *reinterpret_cast<std::int32_t*>(0x815ECC);

	// the choice only helps if the game really runs the requested frametime
	if (s_requestedMsec && msecNow != s_requestedMsec) {
		static bool s_warned = false;

		if (!s_warned) {
			Com_Printf("^3tas_strafebotFps: asked for %i ms frames but got %i ms (unstable fps?), the frametime choice only helps when the game hits it\n", s_requestedMsec, msecNow);
			s_warned = true;
		}
	}
	s_requestedMsec = 0;

	if (strafebotActive && com_maxfps && strafebotFps && strafebotFps->current.enabled) {
		const auto minMsec = Dvar_FindMalleableVar("tas_strafebotMinMsec");
		const auto maxMsec = Dvar_FindMalleableVar("tas_strafebotMaxMsec");

		// the chosen frametime applies to the next frame, so choose it from the state the next frame starts
		// from: this frame's command (with the strafebot's yaw, the real frametime and the snapping) simulated.
		// Choosing from the current state was a frame behind, and with integer velocities the rounding at short
		// frametimes depends on the exact velocity, so the old choices were close to random and stuck to the
		// edges of the range.
		static playerState_s s_nextState{};
		s_nextState = *predictedPlayerState;

		usercmd_s thisCmd = cmd;
		const usercmd_s oldCmd = cmds[(cmdNumber - 1) & CMD_MASK];
		TAS::Player::PredictPlayerState(&s_nextState, &thisCmd, &oldCmd);

		usercmd_s nextCmd = cmd;
		nextCmd.serverTime = s_nextState.commandTime; // no frametime of its own yet, ChooseFrametime tries them all

		if (const auto info = TAS::Player::GetStrafeInfo(pm, &nextCmd, &s_nextState, msecNow > 0 ? 1000 / msecNow : 125)) {
			const auto choice = TAS::Player::ChooseFrametime(*info,
				minMsec ? minMsec->current.integer : 2,
				maxMsec ? maxMsec->current.integer : 16);

			if (choice) {
				if (!s_userMaxFps)
					s_userMaxFps = com_maxfps->current.integer;

				CL_SetMaxFps(com_maxfps, 1000 / choice->msec); // ChooseFrametime only picks msec values with 1000 / (1000 / msec) == msec
				s_requestedMsec = choice->msec;
				switchedFps = true;
			}
		}
	}

	if (!switchedFps && s_userMaxFps && com_maxfps) {
		CL_SetMaxFps(com_maxfps, *s_userMaxFps);
		s_userMaxFps.reset();
	}

}
