#include "cg_cgaz.hpp"
#include "cg_angles.hpp"
#include "cg_local.hpp"
#include "cg_offsets.hpp"
#include "cl/cl_keymove.hpp"
#include "com/com_vector.hpp"
#include "dvar/dvar.hpp"
#include "r/r_drawtools.hpp"
#include "tas/tas.hpp"
#include "tas/tas_camera.hpp"

#include <algorithm>
#include <cmath>

// =============================================================================================
// tas_cgaz
//
// The game accelerates with PM_Accelerate (see TAS::Player::GetOptYaw for the math). With s = the
// speed going into it, W = wishspeed, a = frametime * max(W, stopspeed) * accelerate and theta = the
// angle between the velocity and the wish direction:
//     no acceleration:  theta < acos(W / s)          (the keys don't push past the current speed)
//     best:             theta = acos((W - a) / s)
//     no speed loss up to theta = acos(-a / (2s))
// The strafing helper bar draws those zones at the view yaws that put the wish direction there,
// so the crosshair sitting in green means the current keys accelerate you.
// The numbers come from TAS::Player::GetStrafeInfo: the same state PmoveSingle hands to
// PM_WalkMove / PM_AirMove (ground/air, friction, sprint, stance, weapon speed, jump this frame).
// =============================================================================================
namespace {

	vec4_t ColorBackground{ 0.f, 0.f, 0.f, 0.35f };
	vec4_t ColorGain{ 1.f, 0.15f, 0.15f, 0.85f };     // acceleration bar
	vec4_t ColorLoss{ 0.45f, 0.05f, 0.05f, 0.85f };
	vec4_t ColorNoAccel{ 0.5f, 0.5f, 0.5f, 0.55f };   // strafing helper bar
	vec4_t ColorAccel{ 0.f, 1.f, 0.25f, 0.6f };
	vec4_t ColorMaxTurn{ 1.f, 1.f, 0.f, 0.6f };
	vec4_t ColorCrosshair{ 1.f, 1.f, 1.f, 0.9f };

	struct WorldAxis {
		float yaw;
		const char* name;
		vec4_t band;
		vec4_t tick;
	};

	WorldAxis Axes[] = {
		{   0.f, "X+", { 1.f, 0.2f, 0.2f, 0.3f },    { 1.f, 0.2f, 0.2f, 1.f } },
		{  90.f, "Y+", { 0.2f, 1.f, 0.2f, 0.3f },    { 0.2f, 1.f, 0.2f, 1.f } },
		{ 180.f, "X-", { 0.55f, 0.1f, 0.1f, 0.3f },  { 0.7f, 0.15f, 0.15f, 1.f } },
		{ 270.f, "Y-", { 0.1f, 0.55f, 0.1f, 0.3f },  { 0.15f, 0.7f, 0.15f, 1.f } },
	};

	float Acosd(float x) {
		return RAD2DEG(std::acos(std::clamp(x, -1.f, 1.f)));
	}

	struct Zones {
		float minAngle = 0.f; // below: no acceleration
		float optAngle = 0.f; // the most acceleration
		float maxAngle = 0.f; // above: losing speed
	};

	Zones GetZones(const TAS::StrafeInfo& s) {
		Zones z;

		if (s.speed <= 0.f || s.wishSpeed <= 0.f) {
			z.maxAngle = s.wishSpeed > 0.f ? 90.f : 0.f;
			return z;
		}

		z.minAngle = s.speed > s.wishSpeed ? Acosd(s.wishSpeed / s.speed) : 0.f;
		z.optAngle = std::max(z.minAngle, Acosd((s.wishSpeed - s.accel) / s.speed));
		z.maxAngle = std::max(z.optAngle, Acosd(-s.accel / (2.f * s.speed)));
		return z;
	}

	// horizontal speed change of one PM_Accelerate with the wish direction theta degrees off the velocity
	float SpeedGain(const TAS::StrafeInfo& s, float theta) {
		const double c = std::cos(static_cast<double>(DEG2RAD(theta)));
		const double speed = s.speed;
		const double add = s.wishSpeed - speed * c;

		if (add <= 0.0)
			return 0.f;

		const double acc = std::min(static_cast<double>(s.accel), add);
		const double after = std::sqrt(std::max(0.0, speed * speed + 2.0 * speed * acc * c + acc * acc));
		return static_cast<float>(after - speed);
	}

	// fills the view yaws that put the wish direction between theta1 and theta2 (degrees, theta2 > theta1)
	// on one side (+1 = left of the velocity, -1 = right)
	void FillWishBand(const TAS::StrafeInfo& s, float viewYaw, float side, float theta1, float theta2, float y, float h, const vec4_t color) {
		if (theta2 - theta1 < 0.0001f)
			return;

		const float yaw1 = s.velocityYaw + side * theta1 - s.keyYaw;
		const float yaw2 = s.velocityYaw + side * theta2 - s.keyYaw;
		CG_FillAngleYaw(std::min(yaw1, yaw2), std::max(yaw1, yaw2), viewYaw, y, h, 0.f, color);
	}

	// red, above the crosshair: right = gaining speed (full width = the best possible this frame), left = losing
	void DrawAccelerationBar(const TAS::StrafeInfo& s, const Zones& z, float viewYaw, float y, float h, float scale) {
		const float centerX = static_cast<float>(cgs->refdef.width) / 2.f;
		const float halfWidth = 100.f * scale;

		R_DrawRect("white", centerX - halfWidth, y, halfWidth * 2.f, h, ColorBackground);

		const float best = SpeedGain(s, z.optAngle);
		if (best > 0.f) {
			const float theta = std::fabs(AngleDelta(viewYaw + s.keyYaw, s.velocityYaw));
			const float frac = std::clamp(SpeedGain(s, theta) / best, -1.f, 1.f);

			if (frac > 0.f)
				R_DrawRect("white", centerX, y, frac * halfWidth, h, ColorGain);
			else if (frac < 0.f)
				R_DrawRect("white", centerX + frac * halfWidth, y, -frac * halfWidth, h, ColorLoss);
		}

		R_DrawRect("white", centerX - 0.5f * scale, y - scale, scale, h + 2.f * scale, ColorCrosshair);
	}

	// below the crosshair: grey = no acceleration, green = accelerating (the edge next to yellow is the best),
	// yellow = turning past the best but not losing speed yet (its far edge is the maximum turn)
	void DrawStrafeBar(const TAS::StrafeInfo& s, const Zones& z, float viewYaw, float y, float h, float scale) {
		if (s.wishSpeed <= 0.f)
			return;

		FillWishBand(s, viewYaw, 1.f, -z.minAngle, z.minAngle, y, h, ColorNoAccel);

		for (const float side : { 1.f, -1.f }) {
			FillWishBand(s, viewYaw, side, z.minAngle, z.optAngle, y, h, ColorAccel);
			FillWishBand(s, viewYaw, side, z.optAngle, z.maxAngle, y, h, ColorMaxTurn);
		}

		const float centerX = static_cast<float>(cgs->refdef.width) / 2.f;
		R_DrawRect("white", centerX - 0.5f * scale, y - scale, scale, h + 2.f * scale, ColorCrosshair);
	}

	// lowest: the world axes, a 90 degree band around each with a tick and a label at the exact direction
	void DrawAxesBar(float viewYaw, float y, float h, float scale) {
		const float halfFov = RAD2DEG(std::atan(cgs->refdef.tanHalfFovX));

		for (WorldAxis& axis : Axes) {
			CG_FillAngleYaw(axis.yaw - 45.f, axis.yaw + 45.f, viewYaw, y, h, 0.f, axis.band);

			const float rel = AngleNormalize180(axis.yaw - viewYaw);
			if (std::fabs(rel) >= halfFov)
				continue;

			const float x = CG_ProjectionX(DEG2RAD(rel), 0.f);
			R_DrawRect("white", x - scale, y - scale, 2.f * scale, h + 2.f * scale, axis.tick);
			// label centred under the tick (bigdevFont is roughly 0.55 * height wide per character)
			constexpr float LabelScale = 0.25f;
			const float textScale = LabelScale * scale;
			R_DrawText(axis.name, "fonts/bigdevFont", x - 12.f * textScale, y + h + 26.f * textScale, textScale, textScale, 0.f, axis.tick, 3);
		}
	}
}

void CG_DrawCGaz()
{
	static dvar_s* tas_cgaz = Dvar_FindMalleableVar("tas_cgaz");

	if (!tas_cgaz || !tas_cgaz->current.enabled)
		return;

	const playerState_s* ps = predictedPlayerState;
	if (!ps || cgs->refdef.width == 0 || cgs->refdef.height == 0)
		return;

	const float scale = static_cast<float>(cgs->refdef.height) / 480.f;
	const float centerY = static_cast<float>(cgs->refdef.height) / 2.f;
	const float viewYaw = ps->viewangles[YAW];
	const float screenYaw = TAS::Camera::Yaw(); // tas_start can show another direction than the player's

	DrawAxesBar(screenYaw, centerY + 34.f * scale, 4.f * scale, scale);

	if (ps->pm_type != PM_NORMAL)
		return;

	// the newest command (CL_CreateNewCommands writes cmds[cmdNumber & CMD_MASK])
	const std::int32_t cmdNumber = *reinterpret_cast<std::int32_t*>(0x869534);
	usercmd_s cmd = *CL_GetUserCmd(cmdNumber);

	if (!cmd.forwardmove && !cmd.rightmove)
		cmd.forwardmove = 127; // no keys held: show the zones for W

	const std::int32_t msec = *reinterpret_cast<std::int32_t*>(0x815ECC);
	const std::int32_t fps = msec > 0 ? 1000 / msec : 125;

	const auto info = TAS::Player::GetStrafeInfo(reinterpret_cast<pmove_t*>(0x7FDE88), &cmd, ps, fps);
	if (!info)
		return;

	const Zones zones = GetZones(*info);

	DrawAccelerationBar(*info, zones, viewYaw, centerY - 30.f * scale, 4.f * scale, scale);
	DrawStrafeBar(*info, zones, screenYaw, centerY + 16.f * scale, 10.f * scale, scale);
}
