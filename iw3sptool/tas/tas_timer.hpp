#pragma once

#include <cstdint>

// on-screen time of a TAS run. It runs on the game's command time, so it matches the script to the millisecond
// and doesn't depend on the frame rate.
namespace TAS::Timer {
	void Start(std::int32_t baseTime, std::int32_t firstInputTime);
	void Draw();
	void DrawVelocity(); // horizontal, only during a playback
}

void G_TriggerASM();
