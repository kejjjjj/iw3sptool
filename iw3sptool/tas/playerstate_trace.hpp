#pragma once

#include "tas/tas.hpp"

// 1 = tas_load and tas_start write the player state of every command to a .csv file next to the scripts.
// that's only useful for comparing a run with a simulator, so releases don't have it
#ifndef TAS_TRACE
#define TAS_TRACE 0
#endif

#if TAS_TRACE

// Record post-movement samples. tas_load runs the offline simulator, whereas tas_start
// goes through Pmove. Keep the two separate and preserve repeated client predictions.
#include "cg/cg_offsets.hpp"
#include "com/com_channel.hpp"
#include "fs_utilities.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <locale>
#include <mutex>

namespace TAS::Trace {
	// SP movement clears groundEntityNum to 2175. The shared macro is the MP sentinel.
	constexpr int AirEntity = 2175;

	struct Sample {
		const char* source;
		int ms, index, fps, dt, commandTime, serverTime;
		float x, y, z, vx, vy, vz, pitch, yaw, roll, deltaYaw;
		int ground, entity, flags, pmTime, jumpTime;
		float jumpZ, viewHeight;
		int heightTarget, speed, gravity, sprintStart, sprintEnd, sprintDelay, release;
		int weapon, weaponTime, forward, right, buttons, cmdPitch, cmdYaw, cmdWeapon;
	};

	struct Entry { int ms, fps; };
	inline std::mutex guard;
	inline std::vector<Sample> samples;
	inline std::vector<Entry> schedule;
	inline std::string name = "tas", output;
	inline int baseTime = 0;
	inline bool live = false, draining = false;
	inline ULONGLONG deadline = 0;

	inline void SaveLocked() {
		if (output.empty())
			return;
		std::ofstream out(output, std::ios::trunc);
		out.imbue(std::locale::classic());
		out << std::setprecision(9)
			<< "source,ms,index,fps,dt,commandTime,serverTime,x,y,z,vx,vy,vz,pitch,yaw,roll,deltaYaw,"
			"ground,groundEntity,pmFlags,pmTime,jumpTime,jumpZ,viewHeight,heightTarget,speed,gravity,"
			"sprintStart,sprintEnd,sprintDelay,sprintRelease,weapon,weaponTime,forward,right,buttons,"
			"cmdPitch,cmdYaw,cmdWeapon\n";
		for (const auto& r : samples) {
			out << r.source << ',' << r.ms << ',' << r.index << ',' << r.fps << ',' << r.dt << ','
				<< r.commandTime << ',' << r.serverTime << ',' << r.x << ',' << r.y << ',' << r.z << ','
				<< r.vx << ',' << r.vy << ',' << r.vz << ',' << r.pitch << ',' << r.yaw << ',' << r.roll
				<< ',' << r.deltaYaw << ',' << r.ground << ',' << r.entity << ',' << r.flags << ',' << r.pmTime
				<< ',' << r.jumpTime << ',' << r.jumpZ << ',' << r.viewHeight << ',' << r.heightTarget
				<< ',' << r.speed << ',' << r.gravity << ',' << r.sprintStart << ',' << r.sprintEnd
				<< ',' << r.sprintDelay << ',' << r.release << ',' << r.weapon << ',' << r.weaponTime
				<< ',' << r.forward << ',' << r.right << ',' << r.buttons << ',' << r.cmdPitch << ','
				<< r.cmdYaw << ',' << r.cmdWeapon << '\n';
		}
		out.close();
		if (out)
			Com_Printf("TAS exported %u player states to %s\n", static_cast<unsigned>(samples.size()), output.c_str());
		else
			Com_Printf("^1TAS failed writing %s\n", output.c_str());
	}

	inline void Dump() {
		std::lock_guard lock(guard);
		if (output.empty())
			Com_Printf("No TAS trace available.\n");
		else
			SaveLocked();
	}

	inline void Finish() {
		std::lock_guard lock(guard);
		if (live)
			SaveLocked();
		live = draining = false;
	}

	inline void SetName(const char* filename) {
		Finish();
		name = std::filesystem::path(filename).filename().string();
	}

	inline void Begin(const PlaybackScript& script, int base, bool playback) {
		std::lock_guard lock(guard);
		if (live)
			SaveLocked();
		baseTime = base;
		samples.clear();
		schedule.clear();
		schedule.reserve(script.m_commands.size());
		samples.reserve(script.m_commands.size() * 2);
		for (const auto& c : script.m_commands)
			schedule.push_back({c.time, c.targetFps});
		live = playback;
		draining = false;
		const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count();
		output = fs::exe_path() + "\\iw3sptool\\tas\\" + name + (live ? "_live_" : "_preview_")
			+ std::to_string(stamp) + ".playerstate.csv";
	}

	inline void Capture(const playerState_s* ps, const usercmd_s& cmd, int before, bool preview = false) {
		std::lock_guard lock(guard);
		if (live == preview || schedule.empty() || output.empty())
			return;
		const int ms = cmd.serverTime - baseTime;
		if (ms < 0 || ms > schedule.back().ms)
			return;
		const auto it = std::lower_bound(schedule.begin(), schedule.end(), ms,
			[](const Entry& e, int t) { return e.ms < t; });
		const bool matched = it != schedule.end() && it->ms == ms;
		const auto& sprint = ps->sprintState;
		const char* source = preview ? "preview" : ps == ps_loc ? "local" :
			ps == predictedPlayerState ? "predicted" : "other";
		samples.push_back({source, ms, matched ? static_cast<int>(it - schedule.begin()) : -1,
			matched ? it->fps : 0, ps->commandTime - before, ps->commandTime, cmd.serverTime,
			ps->origin[0], ps->origin[1], ps->origin[2], ps->velocity[0], ps->velocity[1], ps->velocity[2],
			ps->viewangles[0], ps->viewangles[1], ps->viewangles[2], ps->delta_angles[1],
			ps->groundEntityNum != AirEntity, ps->groundEntityNum, ps->pm_flags, ps->pm_time,
			ps->jumpTime, ps->jumpOriginZ, ps->viewHeightCurrent, ps->viewHeightTarget,
			ps->speed, ps->gravity, sprint.lastSprintStart, sprint.lastSprintEnd, sprint.sprintDelay,
			sprint.sprintButtonUpRequired, static_cast<int>(ps->weapon), ps->weaponTime,
			static_cast<signed char>(cmd.forwardmove), static_cast<signed char>(cmd.rightmove),
			cmd.buttons, cmd.angles[0] & 65535, cmd.angles[1] & 65535, cmd.weapon});
	}

	// Stop() runs when the last input is queued. Allow the game to process it before writing.
	inline void Drain() {
		std::lock_guard lock(guard);
		if (live && !draining) {
			deadline = GetTickCount64() + 500;
			draining = true;
		}
	}

	inline void Poll() {
		std::lock_guard lock(guard);
		if (draining && GetTickCount64() >= deadline) {
			live = draining = false;
			SaveLocked();
		}
	}
}

#else

namespace TAS::Trace {
	inline void Dump() {}
	inline void Finish() {}
	inline void SetName(const char*) {}
	inline void Begin(const PlaybackScript&, int, bool) {}
	inline void Capture(const playerState_s*, const usercmd_s&, int, bool = false) {}
	inline void Drain() {}
	inline void Poll() {}
}

#endif
