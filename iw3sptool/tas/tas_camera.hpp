#pragma once

struct cg_s;
struct playerState_s;

// what the viewer sees of a TAS run. The script turns the player for speed, often back and forth with every command, so the
// camera shows where he's going instead. Only the picture changes, never the commands or the player.
namespace TAS::Camera {
	// tas_load simulates the script. every command of it goes here
	void Clear();
	void AddPrediction(int time, int rightmove, const playerState_s& ps);

	void Start(int baseServerTime);
	void Update(int time); // the script's time in this frame
	void Apply(cg_s* cg);

	// the yaw in the middle of the screen
	float Yaw();

	// gives the player the camera's angles while the game draws something that depends on them
	class LendAngles {
	public:
		LendAngles();
		~LendAngles();
		LendAngles(const LendAngles&) = delete;
		LendAngles& operator=(const LendAngles&) = delete;

	private:
		float own[2];
	};
}
