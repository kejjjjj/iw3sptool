#include "tas_camera.hpp"

#include "cg/cg_angles.hpp"
#include "cg/cg_offsets.hpp"
#include "cl/cl_main.hpp"
#include "com/com_vector.hpp"
#include "dvar/dvar.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

extern std::int32_t* realTime;

namespace {
	using Look = std::array<float, 2>; // pitch and yaw

	// where the camera's direction comes from
	enum Source {
		Prediction, // where tas_load says he goes
		Commands,   // the run went another way (a rocket jump for example), but the commands are still known
		Own,        // the script is over, back to the player's own view
		TrackCount = Own
	};

	struct Sample {
		int time;
		bool strafing;
		fvec3 origin;
		std::array<Look, TrackCount> looks;
	};

	constexpr float minTravelSpeed = 100.f; // any slower and the direction of travel means nothing
	constexpr float strafeAngle = 15.f;     // about how far the view is from the direction of travel when strafing
	constexpr float maxError = 64.f;        // the prediction is wrong if the player is further away from it
	constexpr int flipTime = 50;            // ms, long enough for a few flips of the strafebot

	std::vector<Sample> samples;

	// one look for every ms of the script
	std::array<std::vector<Look>, TrackCount> tracks; // for the camera
	std::vector<Look> steady;                         // Commands, only without the strafebot's flips

	bool active = false;
	int baseTime = 0, scriptTime = 0, frameTime = 0, smoothing = 0;
	Source source = Own;
	Look live{}, correction{}, camera{};

	Look OwnLook(const playerState_s& ps) {
		return { ps.viewangles[PITCH], ps.viewangles[YAW] };
	}

	// while he strafes, his view only shows the strafe angle, so look where he's going. otherwise he looks there on purpose
	Look GetLook(const playerState_s& ps, bool strafing, const Look& previous) {
		Look look = OwnLook(ps);

		if (strafing) {
			const bool travels = std::hypot(ps.velocity[0], ps.velocity[1]) > minTravelSpeed;
			look[YAW] = travels ? RAD2DEG(std::atan2(ps.velocity[1], ps.velocity[0])) : previous[YAW];
		}

		return look;
	}

	// moving average. it knows what comes next, so the camera doesn't lag behind
	void Smooth(std::vector<Look>& values, int window) {
		const std::vector<Look> old = values;
		const int half = window / 2, last = static_cast<int>(old.size()) - 1;

		for (const int axis : { PITCH, YAW }) {
			double sum = 0.0;

			for (int i = -half; i <= half; ++i)
				sum += old[std::clamp(i, 0, last)][axis];

			for (int i = 0; i <= last; ++i) {
				values[i][axis] = static_cast<float>(sum / (2 * half + 1));
				sum += static_cast<double>(old[std::min(i + half + 1, last)][axis]) - old[std::max(i - half, 0)][axis];
			}
		}
	}

	std::vector<Look> CreateTrack(Source from) {
		std::vector<Look> track;
		track.reserve(samples.back().time + 1);
		Look look = samples.front().looks[from];

		for (size_t i = 0; i < samples.size(); ++i) {
			// no jumps from 180 to -180
			look[PITCH] = samples[i].looks[from][PITCH];
			look[YAW] += AngleDelta(samples[i].looks[from][YAW], look[YAW]);
			track.resize(i + 1 < samples.size() ? samples[i + 1].time : samples[i].time + 1, look);
		}

		return track;
	}

	const Look& LookAt(const std::vector<Look>& track, int time) {
		return track[std::clamp(time, 0, static_cast<int>(track.size()) - 1)];
	}
}

void TAS::Camera::Clear()
{
	active = false;
	samples.clear();
}

void TAS::Camera::AddPrediction(int time, int rightmove, const playerState_s& ps)
{
	const Look own = OwnLook(ps);
	const float side = rightmove > 0 ? strafeAngle : rightmove < 0 ? -strafeAngle : 0.f;

	samples.push_back({ time, rightmove != 0, fvec3(ps.origin), {
		GetLook(ps, rightmove != 0, samples.empty() ? own : samples.back().looks[Prediction]),
		Look{ own[PITCH], own[YAW] + side }
	} });
}

void TAS::Camera::Start(int baseServerTime)
{
	static dvar_s* tas_cameraSmoothing = Dvar_FindMalleableVar("tas_cameraSmoothing");

	smoothing = tas_cameraSmoothing->current.integer;
	active = smoothing > 0 && !samples.empty();

	if (!active)
		return;

	for (const Source from : { Prediction, Commands }) {
		tracks[from] = CreateTrack(from);

		// three passes are close to a gaussian
		for (int pass = 0; pass < 3; ++pass)
			Smooth(tracks[from], smoothing);
	}

	steady = CreateTrack(Commands);
	Smooth(steady, flipTime);

	baseTime = baseServerTime;
	scriptTime = 0;
	frameTime = *realTime;
	source = Own;
	correction = {};
	live = camera = OwnLook(*predictedPlayerState);
}

void TAS::Camera::Update(int time)
{
	scriptTime = time;
}

void TAS::Camera::Apply(cg_s* cg)
{
	if (!active)
		return;

	static dvar_s* tas_cameraPitch = Dvar_FindMalleableVar("tas_cameraPitch");

	const playerState_s& ps = cg->predictedPlayerState;
	const Source lastSource = source;
	const float fade = std::exp(-static_cast<float>(std::clamp(*realTime - frameTime, 0, 200)) / smoothing);
	frameTime = *realTime;

	Look expected, smoothed;

	if (g_playback_script && g_playback_script->Started()) {
		const int playerTime = ps.commandTime - baseTime;
		const auto next = std::ranges::upper_bound(samples, playerTime, {}, &Sample::time);
		const Sample& sample = next == samples.begin() ? samples.front() : *std::prev(next);

		source = (fvec3(ps.origin) - sample.origin).mag() < maxError ? Prediction : Commands;
		live = GetLook(ps, sample.strafing, live);
		expected = source == Prediction ? sample.looks[Prediction] : LookAt(steady, playerTime);
		smoothed = LookAt(tracks[source], scriptTime);

		// scripts that already look further down keep their pitch
		if (tas_cameraPitch->current.integer > 0)
			smoothed[PITCH] = std::max(smoothed[PITCH], static_cast<float>(tas_cameraPitch->current.integer));
	} else {
		source = Own;
		live = expected = smoothed = OwnLook(ps);
	}

	for (const int axis : { PITCH, YAW }) {
		// nothing jumps when the source changes, the difference fades out
		if (source != lastSource)
			correction[axis] = AngleDelta(camera[axis], smoothed[axis]);

		const float error = AngleDelta(live[axis], expected[axis]);
		correction[axis] = error + AngleDelta(correction[axis], error) * fade;
		camera[axis] = smoothed[axis] + correction[axis];

		// the game has already added the weapon's kick, so don't overwrite it
		cg->refdefViewAngles[axis] += AngleDelta(camera[axis], ps.viewangles[axis]);
	}

	if (source == Own && std::max(std::fabs(correction[PITCH]), std::fabs(correction[YAW])) < 0.05f)
		active = false;
}

float TAS::Camera::Yaw()
{
	return active ? AngleNormalize180(camera[YAW]) : predictedPlayerState->viewangles[YAW];
}

TAS::Camera::LendAngles::LendAngles() : own{ predictedPlayerState->viewangles[PITCH], predictedPlayerState->viewangles[YAW] }
{
	if (!active)
		return;

	for (const int axis : { PITCH, YAW })
		predictedPlayerState->viewangles[axis] = AngleNormalize180(camera[axis]);
}

TAS::Camera::LendAngles::~LendAngles()
{
	for (const int axis : { PITCH, YAW })
		predictedPlayerState->viewangles[axis] = own[axis];
}
