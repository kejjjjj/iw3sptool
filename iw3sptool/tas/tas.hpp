#pragma once

#include <array>

#include "bg/bg_pmove.hpp"
#include "cg/cg_local.hpp"

#include <nlohmann/json.hpp> 

namespace TAS {

	using json = nlohmann::json;

	constexpr int32_t DefaultCommandRate = 250;
	constexpr int32_t MinCommandRate = 1;
	constexpr int32_t MaxCommandRate = 1000;
	constexpr float AngleToShort = 182.0444488525390625f;
	constexpr float ShortToAngle = 1.0f / AngleToShort;

	struct ButtonDefinition {
		std::string_view name;
		std::int32_t value;
	};

	constexpr ButtonDefinition ButtonMap[] = {
		{ "attack",         cmdEnums::fire },
		{ "melee",          cmdEnums::melee },
		{ "use",            cmdEnums::activate },
		{ "reload",         cmdEnums::reload },

		{ "lean_left",      cmdEnums::lean_left },
		{ "lean_right",     cmdEnums::lean_right },

		{ "prone",          cmdEnums::prone },
		{ "crouch",         cmdEnums::crouch },
		{ "jump",           cmdEnums::jump },

		{ "ads_toggle_on",  cmdEnums::ads_toggle_on },
		{ "ads_toggle_off", cmdEnums::ads_toggle_off },

		{ "crouch_hold",    cmdEnums::crouch_hold },
		{ "prone_hold",     cmdEnums::prone_hold },

		{ "steady_aim",     cmdEnums::steady_aim },
		{ "sprint",         cmdEnums::sprint },

		{ "frag",           cmdEnums::frag },
		{ "special_grenade",cmdEnums::special_grenade },

		{ "ads_hold",       cmdEnums::ads_hold },

		{ "no_input",       cmdEnums::no_input },
	};

	enum class AngleType { None, Absolute, Delta, Strafebot };
	struct AngleCommand {
		AngleType type = AngleType::None;
		std::array<float, 3> angles{};
	};

	struct CTasSegment {
		int32_t durationMs = 0;
		int buttons = 0;
		AngleCommand angle;
		int32_t commandRate = DefaultCommandRate;
		int8_t forwardmove = 0;
		int8_t rightmove = 0;
		std::string weapon;
		std::string offHand;
	};

	struct CompiledCommand {
		usercmd_s cmd{};
		int32_t time = 0;
		bool strafebot{};
		int32_t targetFps{125};
	};

	struct TasHeader
	{
		std::optional<std::array<float, 3>> startOrigin;
		std::optional<std::array<float, 3>> startViewangles;
	};

	struct PlaybackScript {
		TasHeader header;
		std::vector<CompiledCommand> m_commands;
	};

	struct Script { 
		TasHeader header;
		std::vector<CTasSegment> segments; 
	};
	struct CommandMeta {
		bool strafebot = false;
		int targetFps = 0;
	};

	// what PM_Accelerate will work with this frame (see GetStrafeInfo)
	struct StrafeInfo {
		bool walking = false;      // ground acceleration (else air)
		float speed = 0.f;         // horizontal speed going into PM_Accelerate (after friction)
		float wishSpeed = 0.f;
		float accel = 0.f;         // frametime * max(wishspeed, stopspeed) * accelerate
		float velocityYaw = 0.f;   // degrees
		float keyYaw = 0.f;        // wish direction relative to the view yaw, degrees
		float velocity[2]{};       // horizontal velocity going into PM_Accelerate
		float frametime = 0.f;     // seconds, the frametime accel was computed for
		int rightmove = 0;         // after the sprint strafe scale
	};

	// the frametime that gains the most horizontal speed per millisecond (see ChooseFrametime)
	struct FrametimeChoice {
		int msec = 0;
		float speedAfter = 0.f;
		float gainPerMs = 0.f;
	};

	std::vector<CompiledCommand> Compile(const Script& script);

    class Player
    {
		friend void ::Pmove(pmove_t* pm);
    public:
		Player(const PlaybackScript& script) : m_script(script) {}

        void Start();
        void Stop();
		void Predict();

        [[nodiscard]]
		bool Active() const { return m_active; }
		bool Started() const { return m_started; }

        void Update();

		static std::optional<float> GetOptYaw(pmove_t* pm, const usercmd_s* cmd, const playerState_s* ps, int32_t fps);
		// the cmd->angles[YAW] value (0..65535) GetOptYaw picks: set it directly, no rounding on the way
		static std::optional<int> GetOptYawShort(pmove_t* pm, const usercmd_s* cmd, const playerState_s* ps, int32_t fps);
		static std::optional<StrafeInfo> GetStrafeInfo(pmove_t* pm, const usercmd_s* cmd, const playerState_s* ps, int32_t fps);
		static std::optional<FrametimeChoice> ChooseFrametime(const StrafeInfo& info, int32_t minMsec, int32_t maxMsec);
		static void PredictPlayerState(playerState_s* ps, usercmd_s* cmd, const usercmd_s* oldCmd);
		std::vector<fvec3> m_predictedPositions;

		std::optional<CommandMeta> FindCommandMeta(int32_t serverTime) const {
			const auto it = m_commandMeta.find(serverTime);
			
			if (it == m_commandMeta.end())
				return std::nullopt;

			return it->second;
		}

    private:

		void InjectNext();
		static int32_t GetRealtime();
		usercmd_s BuildNextCommand(const CompiledCommand& compiled, const playerState_s* state);

    private:

		PlaybackScript m_script;

        size_t m_commandIndex = 0;
        int32_t m_baseServerTime = 0;
		int32_t m_startRealtime = 0;

		bool m_started = false;
        bool m_active = false;

		std::unordered_map<int32_t, CommandMeta> m_commandMeta;
	};

}