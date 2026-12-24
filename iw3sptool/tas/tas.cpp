#include "tas.hpp"
#include "tas/playerstate_trace.hpp"
#include "tas/tas_camera.hpp"
#include "tas/tas_timer.hpp"

#include "cg/cg_offsets.hpp"
#include "g/g_weapon.hpp"
#include "com/com_channel.hpp"
#include "cg/cg_angles.hpp"
#include "r/r_drawtools.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>

#include "com/com_vector.hpp"
#include "dvar/dvar.hpp"

std::int32_t& cmdNumber = *reinterpret_cast<std::int32_t*>(0x869534);
usercmd_s* cmds = reinterpret_cast<usercmd_s*>(8816436);
std::int32_t* serverTime = reinterpret_cast<std::int32_t*>(0x867090);
std::int32_t* realTime = reinterpret_cast<std::int32_t*>(0x85BC18);

[[nodiscard]] int AngleToGame(int angle) { 
    return static_cast<int>(std::lround(static_cast<double>(angle) * TAS::AngleToShort)); 
} 
[[nodiscard]] int AngleToGame(double angle) { 
    return static_cast<int>(std::lround(angle * TAS::AngleToShort));
}

std::vector<TAS::CompiledCommand> TAS::Compile(const Script& script) {
    std::vector<CompiledCommand> commands;

    int32_t timeline = 0;
    std::array<float, 3> currentAngles{};

    if (script.header.startViewangles)
        currentAngles = *script.header.startViewangles;

    CTasSegment fixSegment;
    fixSegment.durationMs = 700;
    fixSegment.commandRate = 250;
	fixSegment.angle.type = AngleType::Absolute;
	fixSegment.angle.angles = currentAngles;

    const_cast<Script&>(script).segments.insert(script.segments.begin(), fixSegment);

    for (const auto& segment : script.segments) {

        const int32_t cmdDelta = 1000 / std::max(1, segment.commandRate);
        const int32_t commandCount = segment.durationMs / cmdDelta;

        const auto startAngles = currentAngles;
        std::array<float, 3> targetAngles = currentAngles;

        switch (segment.angle.type)
        {
        case AngleType::None:
            break;

        case AngleType::Absolute:
            targetAngles = segment.angle.angles;
            break;

        case AngleType::Delta:
            for (int axis = 0; axis < 3; ++axis) {
                targetAngles[axis] = currentAngles[axis] + segment.angle.angles[axis];
            }
            break;
        }

        uint8_t weapon{}, offhand{};

        if (segment.weapon != "none") {
            weapon = static_cast<uint8_t>(G_GetWeaponIndexForName(segment.weapon.c_str()));

            if (!weapon)
                Com_Printf("^3Warning: ^7Invalid weapon name \"%s\" in TAS segment\n", segment.weapon.c_str());
        } if (segment.offHand != "none") {
            offhand = static_cast<uint8_t>(G_GetWeaponIndexForName(segment.offHand.c_str()));

            if (!offhand)
                Com_Printf("^3Warning: ^7Invalid off-hand weapon name \"%s\" in TAS segment\n", segment.offHand.c_str());
        }



        for (int32_t i = 0; i < commandCount; ++i) {
            usercmd_s cmd{};

            const int32_t commandTime = i * cmdDelta;

            cmd.serverTime = timeline + commandTime;
            cmd.buttons = segment.buttons;
            cmd.forwardmove = segment.forwardmove;

            char prevRightmove = commands.size() > 0 ? commands.back().cmd.rightmove : 0;

			if (segment.angle.type == AngleType::Strafebot && segment.rightmove == 0) {
				cmd.rightmove = prevRightmove > 0 ? -127 : 127;
			} else {
				cmd.rightmove = segment.rightmove;
			}

            cmd.weapon = weapon;
            cmd.offHandIndex = offhand;
            cmd.gunXOfs = 0.f;
            cmd.gunYOfs = 0.f;
            cmd.gunZOfs = 0.f;


            switch(segment.angle.type) {
            case AngleType::Delta: {

                const float fraction = commandCount > 1 ? static_cast<float>(i) / static_cast<float>(commandCount - 1) : 1.0f;

                for (int axis = 0; axis < 3; ++axis) {
                    const float angle = startAngles[axis] + (targetAngles[axis] - startAngles[axis]) * fraction;
                    cmd.angles[axis] = ANGLE2SHORT(angle);
                }
                break;
			}
            default:
                for (int axis = 0; axis < 3; ++axis)
                    cmd.angles[axis] = ANGLE2SHORT(targetAngles[axis]);
                break;
            }

            commands.push_back({ cmd, cmd.serverTime, segment.angle.type == AngleType::Strafebot, segment.commandRate });
        }

        timeline += commandCount * cmdDelta;

        if (segment.angle.type != AngleType::None)
            currentAngles = targetAngles;
    }

    CTasSegment lastfixSegment;
    lastfixSegment.durationMs = 1000;
    lastfixSegment.commandRate = 250;
    lastfixSegment.angle.type = AngleType::None;
    const_cast<Script&>(script).segments.insert(script.segments.begin(), lastfixSegment);
    return commands;
}

void TAS::Player::Start()
{
    Stop();

    m_active = true;
    m_started = false;

    m_commandIndex = 0;
    m_baseServerTime = *serverTime;
    m_startRealtime = 0;

    m_commandMeta.clear();
    m_commandMeta.reserve(m_script.m_commands.size());

    (fvec3&)ps_loc->delta_angles = fvec3(0.f);

    if (m_script.header.startOrigin) {
        VectorCopy(m_script.header.startOrigin->data(), ps_loc->origin);
    }

}
void TAS::Player::Predict() {
    m_active = true;

    m_commandIndex = 0;
    m_baseServerTime = *serverTime;
    m_startRealtime = 0;

    m_commandMeta.clear();
    m_commandMeta.reserve(m_script.m_commands.size());

    playerState_s tempPs = *predictedPlayerState;
    (fvec3&)tempPs.delta_angles = fvec3(0.f);

    if (m_script.header.startOrigin) {
        VectorCopy(m_script.header.startOrigin->data(), tempPs.origin);
    }

    if (m_script.header.startViewangles) {
        VectorCopy(m_script.header.startViewangles->data(), tempPs.viewangles);
    }

    tempPs.commandTime = m_baseServerTime;
    usercmd_s oldcmd = cmds[(cmdNumber - 1) & CMD_MASK];

    Trace::Begin(m_script, m_baseServerTime, false);
    Camera::Clear();
    m_predictedPositions.clear();
    m_predictedPositions.reserve(m_script.m_commands.size());

    for (auto& compiled : m_script.m_commands) {
        usercmd_s cmd = compiled.cmd;
        cmd.serverTime += m_baseServerTime;

        m_commandMeta[cmd.serverTime] = {
            compiled.strafebot,
            compiled.targetFps,
        };

        compiled.cmd.gunPitch = tempPs.viewangles[PITCH];
        compiled.cmd.gunYaw = tempPs.viewangles[YAW];

        const int before = tempPs.commandTime;
        PredictPlayerState(&tempPs, &cmd, &oldcmd);
        Trace::Capture(&tempPs, cmd, before, true);
        Camera::AddPrediction(compiled.time, compiled.cmd.rightmove, tempPs);
        oldcmd = cmd;

        m_predictedPositions.push_back(tempPs.origin);
    }

    Trace::Dump();
    m_active = false;
}
void TAS::Player::Stop()
{
    Trace::Drain();
    m_active = false;
    m_started = false;

    m_commandIndex = 0;
    m_startRealtime = 0;
    m_baseServerTime = 0;

}

void TAS::Player::Update()
{
    if (!m_active)
        return;

    if (!m_started)
    {
        if (((fvec3&)predictedPlayerState->velocity).mag_sq() != 0.f)
            return;

        m_baseServerTime = *serverTime;
        Trace::Begin(m_script, m_baseServerTime, true);
        m_startRealtime = GetRealtime();
        m_started = true;

        // the timer starts when the last command without any input ends
        int32_t firstInput = 0;
        for (const auto& command : m_script.m_commands) {
            if (command.cmd.forwardmove || command.cmd.rightmove || (command.cmd.buttons & ~cmdEnums::no_input))
                break;
            firstInput = command.time;
        }
        Timer::Start(m_baseServerTime, m_baseServerTime + firstInput);
        Camera::Start(m_baseServerTime);
    }

    if (playersKb[KB_MOVELEFT].active || playersKb[KB_MOVERIGHT].active || playersKb[KB_FORWARD].active || playersKb[KB_BACKWARD].active)
        return Stop();

    const int32_t elapsed = GetRealtime() - m_startRealtime;
    Camera::Update(elapsed);

    while (m_commandIndex < m_script.m_commands.size())
    {
        const auto& command = m_script.m_commands[m_commandIndex];

        if (command.time > elapsed)
            break;

        InjectNext();
    }

    if (m_commandIndex >= m_script.m_commands.size())
        Stop();
}

void TAS::Player::InjectNext()
{
    if (m_commandIndex >= m_script.m_commands.size())
        return;

    const auto& compiled = m_script.m_commands[m_commandIndex];

    playerState_s* state = predictedPlayerState;
    usercmd_s cmd = BuildNextCommand(compiled, state);

    const int cmdNum = (++cmdNumber) & CMD_MASK;
    cmds[cmdNum] = cmd;

    m_commandMeta[cmd.serverTime] = {
        .strafebot = compiled.strafebot,
        .targetFps = compiled.targetFps
    };

    ++m_commandIndex;
}

int32_t TAS::Player::GetRealtime() {
    return static_cast<int32_t>(*realTime);
}
usercmd_s TAS::Player::BuildNextCommand(const CompiledCommand& compiled, const playerState_s* state) {
    usercmd_s cmd = compiled.cmd;
    cmd.serverTime += m_baseServerTime;

    if (!cmd.weapon)
        cmd.weapon = static_cast<uint8_t>(state->weapon);

    if (!cmd.offHandIndex)
        cmd.offHandIndex = static_cast<uint8_t>(state->offHandIndex);

    return cmd;
}
// =============================================================================================
// OPTIMAL STRAFE YAW (singleplayer PM_AirMove / PM_WalkMove)
//
// Both moves accelerate the same way (PM_Accelerate, not on a ladder):
//     addspeed   = wishspeed - dot(velocity, wishdir)
//     accelspeed = min(addspeed, frametime * max(wishspeed, stopspeed) * accel)
//     velocity  += accelspeed * wishdir
// air:    accel = 1, wishspeed = ps->speed * max(|F|,|R|) / 127 (* 0.4 walk/lean), no friction
// ground: accel = 9 / 12 crouched / 19 prone (* 0.25 PMF_TIME_LAND, 1 on slick/knockback),
//         wishspeed = PM_CmdScale_Walk (back/strafe/sprint/stance/weapon scales), and PM_Friction
//         runs first; with sprint the game also scales rightmove by player_sprintStrafeSpeedScale.
//
// With s = the speed going into the accelerate step, a = the accel term and theta = the angle
// between velocity and wishdir:
//     theta >= theta*: speed^2 = s^2 + 2*s*a*cos(theta) + a^2        (grows as theta shrinks)
//     theta <= theta*: speed^2 = s^2 * sin^2(theta) + wishspeed^2     (grows as theta grows)
// so the best angle is where the two meet:
//     theta* = acos((wishspeed - a) / s)            (0 when s <= wishspeed - a)
//
// That analytic angle is only the seed. The real yaw is an int16 (cmd->angles), and slopes,
// collisions, inertia and jumping change the result a little, so the seed is refined on the
// int16 yaw grid by running the game's own PM_WalkMove / PM_AirMove on copies of the state
// (from SimulatePmoveSetup, the same state PmoveSingle hands to the move functions) and keeping
// the yaw with the highest horizontal speed after the move. With pm_multiplayer (velocity snapped
// to integers in PM_FoliageSnd) the speed is a staircase, so it scans like the MP strafe assist.
//
// Returns the yaw change relative to ps->viewangles[YAW] that the callers in bg_pmove.cpp add
// back (cmd->angles[YAW] = ANGLE2SHORT(viewangles + result + delta_angles)); the result lands on
// the exact int16 the search picked. `fps` is only a fallback: the frametime comes from
// cmd->serverTime - ps->commandTime, which is what PmoveSingle will use.
// =============================================================================================
namespace {

	constexpr float ShortStep = 360.f / 65536.f;

	float DvarValue(const char* name, float fallback) {
		const dvar_s* dvar = Dvar_FindMalleableVar(name);
		return dvar ? dvar->current.value : fallback;
	}

	bool DvarEnabled(const char* name) {
		const dvar_s* dvar = Dvar_FindMalleableVar(name);
		return dvar && dvar->current.enabled;
	}

	// viewangles[YAW] that PM_UpdateViewAngles_Clamp produces for cmd->angles[YAW] == angle (deltaYaw = ps->delta_angles[YAW])
	float YawFromShort(int angle, float deltaYaw) {
		float v = (static_cast<float>(angle) * ShortStep + deltaYaw) * (1.f / 360.f);
		const float yaw = (v - std::floor(v + 0.5f)) * 360.f;
		v = yaw * (1.f / 360.f);
		return (v - std::floor(v + 0.5f)) * 360.f;
	}

	int ShortFromYaw(float yaw, float deltaYaw) {
		return static_cast<int>(std::lround((yaw - deltaYaw) / ShortStep) & 65535);
	}

	// PM_CmdScale * |F, R| (PM_AirMove)
	float AirWishSpeed(const playerState_s* ps, int forwardmove, int rightmove) {
		const int largest = std::max(std::abs(forwardmove), std::abs(rightmove));
		float wishSpeed = static_cast<float>(ps->speed) * static_cast<float>(largest) / 127.f;

		if ((ps->pm_flags & PMF_WALKING) != 0 || ps->leanf != 0.f)
			wishSpeed *= 0.4f;

		return wishSpeed;
	}

	// PM_CmdScaleForStance
	float StanceScale(const playerState_s* ps, int localServerTime) {
		if (ps->viewHeightLerpTime) {
			const float frac = static_cast<float>(localServerTime - ps->viewHeightLerpTime) * 0.0025f;

			if (frac > 0.f) {
				const float f = std::min(frac, 1.f);

				if (ps->viewHeightLerpTarget == 11)
					return (1.f - f) * 0.65f + f * 0.15f;
				if (ps->viewHeightLerpTarget == 40 && !ps->viewHeightLerpDown)
					return (1.f - f) * 0.15f + f * 0.65f;
			}
		}

		if (ps->viewHeightTarget == 40)
			return 0.65f;
		if (ps->viewHeightTarget == 11)
			return 0.15f;
		return 1.f;
	}

	// PM_CmdScale_Walk * |F, R| (PM_WalkMove). The shellshock slowdown isn't known here; the search covers it.
	float WalkWishSpeed(const playerState_s* ps, int forwardmove, int rightmove, int localServerTime) {
		const float fwd = forwardmove >= 0
			? static_cast<float>(forwardmove)
			: DvarValue("player_backSpeedScale", 0.7f) * static_cast<float>(forwardmove);
		const float side = DvarValue("player_strafeSpeedScale", 0.8f) * static_cast<float>(rightmove);
		const float largest = std::max(std::fabs(fwd), std::fabs(side));

		if (largest == 0.f)
			return 0.f;

		const bool adsProne = (ps->pm_flags & PMF_PRONE) != 0 && ps->fWeaponPosFrac > 0.f;

		float wishSpeed = static_cast<float>(ps->speed) * largest / 127.f;

		if ((ps->pm_flags & PMF_WALKING) != 0 || ps->leanf != 0.f || adsProne)
			wishSpeed *= 0.4f;
		if ((ps->pm_flags & PMF_SPRINTING) != 0)
			wishSpeed *= DvarValue("player_sprintSpeedScale", 1.5f);

		wishSpeed *= StanceScale(ps, localServerTime);

		if (ps->weapon) {
			if (const WeaponDef* weapon = BG_WeaponNames[ps->weapon]) {
				if (weapon->moveSpeedScale > 0.f && (ps->pm_flags & PMF_WALKING) == 0 && !adsProne)
					wishSpeed *= weapon->moveSpeedScale;
				else if (weapon->adsMoveSpeedScale > 0.f)
					wishSpeed *= weapon->adsMoveSpeedScale;
			}
		}

		return wishSpeed * ps->moveSpeedScaleMultiplier;
	}

	// the accel argument PM_WalkMove passes to PM_Accelerate
	float WalkAccelerate(const playerState_s* ps, const pml_t* pml) {
		float accel;

		if ((pml->groundTrace.surfaceFlags & 2) != 0 || (ps->pm_flags & PMF_TIME_KNOCKBACK) != 0)
			accel = 1.f;
		else if (ps->viewHeightTarget == 11)
			accel = 19.f;
		else if (ps->viewHeightTarget == 40)
			accel = 12.f;
		else
			accel = 9.f;

		if ((ps->pm_flags & PMF_TIME_LAND) != 0)
			accel *= 0.25f;

		return accel;
	}
}

namespace {

	// playerState_s is large, keep the copies off the stack. thread_local: GetOptYaw runs from the game's
	// Pmove, the client's CL_CreateNewCommands and the cgaz HUD.
	thread_local playerState_s s_base{};
	thread_local playerState_s s_work{};

	struct MoveResult {
		float x{}, y{};
		bool walking{};
	};

	// the state PmoveSingle hands to PM_WalkMove / PM_AirMove, plus PM_Accelerate's inputs for these keys
	struct StrafeContext {
		pmove_t pm{};
		pml_t pml{};
		bool walking{};         // PM_WalkMove (else PM_AirMove)
		bool airAccelerate{};   // accelerates like PM_AirMove (in the air, or Jump_Check jumps this frame)
		int forwardmove{};
		int rightmove{};        // after the sprint strafe scale
		float coastSpeed{};     // horizontal speed going into PM_Accelerate (after friction / jump slowdown)
		float wishSpeed{};
		float accel{};          // frametime * max(wishspeed, stopspeed) * accelerate
		float velocityYaw{};
		float keyYaw{};         // wishdir relative to the view yaw
	};

	// one PM_WalkMove / PM_AirMove on a copy of s_base, with this view yaw
	MoveResult RunMove(const StrafeContext& ctx, float yaw, bool keys, bool snap) {
		std::memcpy(&s_work, &s_base, offsetof(playerState_s, hud)); // the rest is never touched by pmove

		pmove_t movePm = ctx.pm;
		movePm.ps = &s_work;

		pml_t movePml = ctx.pml;

		if (!keys) {
			movePm.cmd.forwardmove = 0;
			movePm.cmd.rightmove = 0;
		}

		s_work.viewangles[YAW] = yaw;
		AngleVectors(s_work.viewangles, movePml.forward, movePml.right, movePml.up);

		if (movePml.walking)
			PM_WalkMove_f(&movePm, &movePml);
		else
			PM_AirMove_f(&movePm, &movePml);

		if (snap) {
			// pm_multiplayer: PmoveSingle runs PM_GroundTrace (landing clips the velocity) before
			// PM_FoliageSnd rounds it with Sys_SnapVector (fistp, round to nearest even == lrintf)
			PM_GroundTrace_(&movePm, &movePml);

			for (int i = 0; i < 3; ++i)
				s_work.velocity[i] = static_cast<float>(std::lrintf(s_work.velocity[i]));
		}

		return { s_work.velocity[0], s_work.velocity[1], movePml.walking != 0 };
	}

	bool PrepareStrafe(pmove_t* _pm, const usercmd_s* cmd, const playerState_s* ps, int32_t fps, StrafeContext& ctx) {

		if (!_pm || !cmd || !ps || ps->pm_type != PM_NORMAL)
			return false;

		s_base = *ps;

		ctx.pm = *_pm;
		ctx.pm.ps = &s_base;
		ctx.pm.cmd = *cmd;

		if (ctx.pm.cmd.serverTime <= s_base.commandTime)
			ctx.pm.cmd.serverTime = s_base.commandTime + std::max(1, 1000 / std::max(1, fps));

		// everything PmoveSingle does before the move (ground trace, sprint, duck, timers, ...)
		ctx.pml = pml_t{};
		if (!SimulatePmoveSetup(&ctx.pm, &ctx.pml) || (s_base.pm_flags & PMF_LADDER) != 0)
			return false;

		s_work = s_base;

		ctx.walking = ctx.pml.walking != 0;
		ctx.forwardmove = ctx.pm.cmd.forwardmove;
		ctx.rightmove = ctx.pm.cmd.rightmove;

		// PM_WalkMove scales the strafe key while sprinting (before Jump_Check, so a jump keeps it)
		if (ctx.walking && (s_base.pm_flags & PMF_SPRINTING) != 0)
			ctx.rightmove = static_cast<char>(static_cast<int>(DvarValue("player_sprintStrafeSpeedScale", 0.667f) * static_cast<float>(ctx.rightmove)));

		// no keys: the speed going into PM_Accelerate (friction, jump slowdown) and whether Jump_Check jumps
		const MoveResult coast = RunMove(ctx, s_base.viewangles[YAW], false, false);
		ctx.coastSpeed = std::sqrt(coast.x * coast.x + coast.y * coast.y);
		ctx.airAccelerate = !ctx.walking || !coast.walking;

		const float stopSpeed = DvarValue("stopspeed", 100.f);

		if (ctx.airAccelerate) {
			ctx.wishSpeed = AirWishSpeed(&s_base, ctx.forwardmove, ctx.rightmove);
			ctx.accel = ctx.pml.frametime * std::max(ctx.wishSpeed, stopSpeed);
		} else {
			ctx.wishSpeed = WalkWishSpeed(&s_base, ctx.forwardmove, ctx.rightmove, ctx.pm.cmd.serverTime);
			ctx.accel = ctx.pml.frametime * std::max(ctx.wishSpeed, stopSpeed) * WalkAccelerate(&s_base, &ctx.pml);
		}

		ctx.keyYaw = RAD2DEG(std::atan2(static_cast<float>(-ctx.rightmove), static_cast<float>(ctx.forwardmove)));

		const float speed = std::sqrt(s_base.velocity[0] * s_base.velocity[0] + s_base.velocity[1] * s_base.velocity[1]);
		ctx.velocityYaw = speed >= 0.1f
			? RAD2DEG(std::atan2(s_base.velocity[1], s_base.velocity[0]))
			: s_base.viewangles[YAW] + ctx.keyYaw; // standing still: the direction the keys push

		return true;
	}
}

std::optional<TAS::StrafeInfo> TAS::Player::GetStrafeInfo(pmove_t* pm, const usercmd_s* cmd, const playerState_s* ps, int32_t fps) {

	StrafeContext ctx;
	if (!PrepareStrafe(pm, cmd, ps, fps, ctx))
		return std::nullopt;

	StrafeInfo info;
	info.walking = !ctx.airAccelerate;
	info.speed = ctx.coastSpeed;
	info.wishSpeed = ctx.wishSpeed;
	info.accel = ctx.accel;
	info.velocityYaw = ctx.velocityYaw;
	info.keyYaw = ctx.keyYaw;
	info.velocity[0] = s_base.velocity[0];
	info.velocity[1] = s_base.velocity[1];
	info.frametime = ctx.pml.frametime;
	info.rightmove = ctx.rightmove;
	return info;
}

// =============================================================================================
// Frametime choice (port of the MP strafe assist's msec search, for the manual strafebot)
//
// Air only. For every frametime in [minMsec, maxMsec]: the analytic best angle
// acos((W - a) / s), a coarse scan around it (-5..+20 degrees, 0.25 steps; with integer velocities
// the real best moves away from the analytic one) and a fine scan (0.01 steps, ties go to the angle
// closest to the analytic one). Each candidate is one PM_AirMove acceleration followed by
// Sys_SnapVector when pm_multiplayer is on, no collisions. The frametime with the most
// (speed after - speed now) / msec wins. Pure math, so it's cheap enough to run every frame.
// =============================================================================================
std::optional<TAS::FrametimeChoice> TAS::Player::ChooseFrametime(const StrafeInfo& info, int32_t minMsec, int32_t maxMsec) {

	if (info.walking || info.rightmove == 0 || info.frametime <= 0.f || info.wishSpeed <= 0.f)
		return std::nullopt;

	const float vx = info.velocity[0];
	const float vy = info.velocity[1];
	const float speed = std::sqrt(vx * vx + vy * vy);

	if (speed < 1.f)
		return std::nullopt;

	minMsec = std::clamp(minMsec, 1, 200);
	maxMsec = std::clamp(maxMsec, minMsec, 200);

	const bool snap = DvarEnabled("pm_multiplayer");
	const float wishSpeed = info.wishSpeed;
	const float accelPerMs = info.accel / (info.frametime * 1000.f); // max(W, stopspeed) * accelerate / 1000
	const float side = info.rightmove > 0 ? -1.f : 1.f;              // same turn direction as GetOptYaw
	const float velocityYaw = DEG2RAD(info.velocityYaw);

	// Sys_SnapVector, except that a value within RoundingMargin of .5 rounds towards zero (the smaller speed).
	// This model's float math (continuous yaw, its own trig) differs from the game's (int16 yaw, normalized
	// forward/right) by up to ~1e-4, so a gain that needs a component to land exactly on .5 may not exist in
	// the game. Those phantom gains are worth more per ms than real acceleration at short frametimes, and
	// they kept the choice stuck at the edge of the range while the speed stayed the same.
	constexpr float RoundingMargin = 0.002f;
	const auto SnapPessimistic = [](float v) {
		const float whole = std::trunc(v);
		if (std::fabs(std::fabs(v - whole) - 0.5f) < RoundingMargin)
			return whole;
		return static_cast<float>(std::lrintf(v));
	};

	// horizontal speed after one air acceleration with the wish direction theta degrees off the velocity
	const auto SpeedAfter = [&](float theta, int msec) {
		const float wishYaw = velocityYaw + side * DEG2RAD(theta);
		const float deltaX = std::cos(wishYaw);
		const float deltaY = std::sin(wishYaw);

		float x = vx;
		float y = vy;

		const float addSpeed = wishSpeed - (x * deltaX + y * deltaY);
		if (addSpeed > 0.f) {
			const float accelSpeed = std::min(addSpeed, accelPerMs * static_cast<float>(msec));
			x += accelSpeed * deltaX;
			y += accelSpeed * deltaY;
		}

		if (snap) {
			x = SnapPessimistic(x);
			y = SnapPessimistic(y);
		}

		return std::sqrt(x * x + y * y);
	};

	std::optional<FrametimeChoice> best;

	for (int32_t msec = minMsec; msec <= maxMsec; ++msec) {

		// only frametimes com_maxfps can produce (msec = 1000 / com_maxfps): all of 1..35, some above
		if (1000 / (1000 / msec) != msec)
			continue;

		const float accel = accelPerMs * static_cast<float>(msec);
		const float baseTheta = RAD2DEG(std::acos(std::clamp((wishSpeed - accel) / speed, -1.f, 1.f)));

		float bestTheta = baseTheta;
		float bestSpeed = SpeedAfter(baseTheta, msec);

		for (float offset = -5.f; offset <= 20.f; offset += 0.25f) {
			const float theta = baseTheta + offset;
			const float after = SpeedAfter(theta, msec);

			if (after > bestSpeed || (after == bestSpeed && std::fabs(theta - baseTheta) < std::fabs(bestTheta - baseTheta))) {
				bestSpeed = after;
				bestTheta = theta;
			}
		}

		const float coarseBest = bestTheta;
		for (float offset = -0.25f; offset <= 0.25f; offset += 0.01f) {
			const float theta = coarseBest + offset;
			const float after = SpeedAfter(theta, msec);

			if (after > bestSpeed || (after == bestSpeed && std::fabs(theta - baseTheta) < std::fabs(bestTheta - baseTheta))) {
				bestSpeed = after;
				bestTheta = theta;
			}
		}

		const float gainPerMs = (bestSpeed - speed) / static_cast<float>(msec);

		if (!best || gainPerMs > best->gainPerMs)
			best = FrametimeChoice{ msec, bestSpeed, gainPerMs };
	}

	// nothing gains anything (e.g. faster than the keys can push): leave the frametime alone
	if (!best || best->gainPerMs <= 0.f)
		return std::nullopt;

	return best;
}

std::optional<float> TAS::Player::GetOptYaw(pmove_t* pm, const usercmd_s* cmd, const playerState_s* ps, int32_t fps) {

	const auto angle = GetOptYawShort(pm, cmd, ps, fps);
	if (!angle)
		return std::nullopt;

	// the middle of the int16 step, so the caller's ANGLE2SHORT truncation lands exactly on the angle
	const float targetAngle = (static_cast<float>(*angle) + 0.5f) * ShortStep;
	return targetAngle - ps->viewangles[YAW] - ps->delta_angles[YAW];
}

std::optional<int> TAS::Player::GetOptYawShort(pmove_t* _pm, const usercmd_s* cmd, const playerState_s* ps, int32_t fps) {

	if (!cmd || cmd->rightmove == 0)
		return std::nullopt;

	StrafeContext ctx;
	if (!PrepareStrafe(_pm, cmd, ps, fps, ctx))
		return std::nullopt;

	if (ctx.pm.cmd.rightmove == 0) // the game zeroed the keys this frame
		return std::nullopt;

	const float speed = std::sqrt(s_base.velocity[0] * s_base.velocity[0] + s_base.velocity[1] * s_base.velocity[1]);
	if (speed < 0.1f) // no direction to strafe around
		return std::nullopt;

	const pmove_t& pm = ctx.pm;
	const float coastSpeed = ctx.coastSpeed;
	const float wishSpeed = ctx.wishSpeed;
	const float accel = ctx.accel;
	const auto Move = [&](float yaw, bool keys, bool snap) { return RunMove(ctx, yaw, keys, snap); };

	const float theta = coastSpeed > 0.f
		? RAD2DEG(std::acos(std::clamp((wishSpeed - accel) / coastSpeed, -1.f, 1.f)))
		: 0.f;

	const float velocityYaw = ctx.velocityYaw;
	const float keyYaw = ctx.keyYaw; // wishdir relative to the view
	const float side = pm.cmd.rightmove > 0 ? -1.f : 1.f; // right key turns right (yaw decreases), left key turns left
	const float deltaYaw = ps->delta_angles[YAW]; // the game: view yaw = SHORT2ANGLE(cmd yaw) + delta_angles

	const auto YawFor = [&](float t) { return velocityYaw + side * t - keyYaw; };

	// ---- refine on the int16 yaw grid with the game's own move ----
	const bool snap = DvarEnabled("pm_multiplayer");

	struct Sample { int angle; double speed; };
	std::array<Sample, 256> samples{};
	size_t sampleCount = 0;

	const auto Evaluate = [&](int angle) -> double {
		angle &= 65535;

		for (size_t i = 0; i < sampleCount; ++i) {
			if (samples[i].angle == angle)
				return samples[i].speed;
		}

		const MoveResult r = Move(YawFromShort(angle, deltaYaw), true, snap);
		const double s = std::sqrt(static_cast<double>(r.x) * r.x + static_cast<double>(r.y) * r.y);

		if (sampleCount < samples.size())
			samples[sampleCount++] = { angle, s };

		return s;
	};

	const int seedAngle = ShortFromYaw(YawFor(theta), deltaYaw);

	// int16 steps between two angles, around the circle
	const auto Distance = [](int a, int b) {
		const int d = (a - b) & 65535;
		return std::min(d, 65536 - d);
	};

	int bestAngle = seedAngle;
	double bestSpeed = Evaluate(bestAngle);
	int step = 16;

	// higher speed wins; on a tie (common with pm_multiplayer's integer velocities) the angle closest to the
	// analytic one wins, like the MP strafe assist, so the view doesn't jitter between equal angles
	const auto TryAngle = [&](int angle) {
		angle &= 65535;
		const double s = Evaluate(angle);

		if (s > bestSpeed || (s == bestSpeed && Distance(angle, seedAngle) < Distance(bestAngle, seedAngle))) {
			bestSpeed = s;
			bestAngle = angle;
			return true;
		}

		return false;
	};

	if (snap) {
		// integer velocities: coarse scan around the analytic angle, then a fine one (like the MP strafe assist)
		for (float offset = -5.f; offset <= 20.f; offset += 0.25f)
			TryAngle(ShortFromYaw(YawFor(theta + offset), deltaYaw));

		const int center = bestAngle;
		for (int offset = -46; offset <= 46; offset += 2)
			TryAngle(center + offset);

		step = 1;
	}

	// compass search: the speed has a single sharp peak at theta*, so this lands on the best int16
	int lastDir = 0;
	for (int iteration = 0; iteration < 64 && step > 0 && sampleCount < samples.size(); ++iteration) {
		const int firstDir = lastDir ? lastDir : 1;
		bool moved = false;

		for (const int dir : { firstDir, -firstDir }) {
			if (TryAngle(bestAngle + dir * step)) {
				if (dir == lastDir)
					step = std::min(step * 2, 2048);

				lastDir = dir;
				moved = true;
				break;
			}
		}

		if (!moved) {
			step /= 2;
			lastDir = 0;
		}
	}

	return bestAngle;
}

#include "bg/bg_pmove.hpp"
void TAS::Player::PredictPlayerState(playerState_s* ps, usercmd_s* cmd, const usercmd_s* oldCmd) {

    pmove_t pm = *(pmove_t*)0x7FDE88;
    pm.ps = ps;
	pm.cmd = *cmd;
	pm.oldcmd = *oldCmd;
    //Pmove(&pm);
	
    SimulatePmove(&pm);
    *cmd = pm.cmd;

}