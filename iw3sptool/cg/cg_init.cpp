#include <chrono>
#include <thread>

#include "pch.hpp"
#include "cg_offsets.hpp"
#include "utils/engine.hpp"
#include <cmd.hpp>
#include "cg_hooks.hpp"
#include <dvar/dvar.hpp>
#include "cm/cm_export.hpp"
#include "cm/cm_entity.hpp"
#include "cm/cm_brush.hpp"
#include "cl/cl_main.hpp"
#include "tas/playerstate_trace.hpp"

const unsigned char completeVersion[] =
{
    BUILD_YEAR_CH0, BUILD_YEAR_CH1, BUILD_YEAR_CH2, BUILD_YEAR_CH3,
    '-',
    BUILD_MONTH_CH0, BUILD_MONTH_CH1,
    '-',
    BUILD_DAY_CH0, BUILD_DAY_CH1,
    'T',
    BUILD_HOUR_CH0, BUILD_HOUR_CH1,
    ':',
    BUILD_MIN_CH0, BUILD_MIN_CH1,
    ':',
    BUILD_SEC_CH0, BUILD_SEC_CH1,
    '\0'
};

void CG_Init()
{
    using namespace std::chrono_literals;

    while (!dx->device) {
        std::this_thread::sleep_for(300ms);
    }

 
    Engine::Tools::nop(0x592B9C);

    Engine::Tools::write_bytes(0x628948, "\x90\x90"); //jnz -> nop

    
    //hook::write_addr(0x433BB0, "\xC3", 1);

    Cmd_AddCommand("cm_showCollisionFilter", CM_ShowCollisionFilter);
    Cmd_AddCommand("cm_showEntities", Cmd_ShowEntities_f);
    Cmd_AddCommand("cm_mapexport", CM_MapExport);
    Cmd_AddCommand("tas_load", LoadTasScript_f);
    Cmd_AddCommand("tas_start", StartTasScript_f);
#if TAS_TRACE
    Cmd_AddCommand("tas_dump", TAS::Trace::Dump);
#endif

    dvar_limits l{};
    dvar_value v{};

    static const char* poly_types[] = {"Edges", "Polygons", "Both"};
    static const char* showCollisionNames[] = { "Disabled", "Brushes", "Terrain", "Both"};
    static const char* elevator_types[] = { "Disabled", "Enabled", "Include Corners" };
    static const char* entity_info[] = { "Disabled", "Enabled", "Verbose" };
    static const char* timer_modes[] = { "Disabled", "Enabled", "With triggers" };
    static const char* strafebot_modes[] = { "Disabled", "Enabled", "W+A/W+D only" };


    l.enumeration.stringCount = 4;
    l.enumeration.strings = showCollisionNames;
    v.integer = 3; //both


    Dvar_RegisterNew("cm_showCollision", dvar_type::enumeration, dvar_flags::saved, 
        "Select whether to show the terrain, brush or all collision surface groups", v, l);
    
    l.enumeration.stringCount = 3;
    l.enumeration.strings = poly_types;
    v.integer = 2; //both

    Dvar_RegisterNew("cm_showCollisionPolyType", dvar_type::enumeration, dvar_flags::saved, 
        "Select whether to display the collision surfaces as wireframe or poly interiors", v, l);

    v.value = 2000;
    l.value.max = FLT_MAX;
    l.value.min = 0.f;

    Dvar_RegisterNew("cm_showCollisionDist", dvar_type::value, dvar_flags::saved, "Maximum distance to show collision surfaces", v, l);

    v.value = 0.1f;
    l.value.max = 1.f;
    l.value.min = 0.f;
    Dvar_RegisterNew("cm_showCollisionPolyAlpha", dvar_type::value, dvar_flags::saved, "Collision transparency", v, l);

    v.value = 0.5f;
    l.value.max = 1.f;
    l.value.min = 0.f;
    Dvar_RegisterNew("cm_radiation_radius_scale", dvar_type::value, dvar_flags::saved, 
        "the scale of the actual radiation zone within the radius of the trigger (restart the level if this doesn't do anything)\n"
        "see maps\\_radiation::updateRadiationDosage()" , v, l);

    v.integer = true; // write the full 4 bytes, not just the low byte of the union

    static std::string date = std::string(__DATE__) + " - " + std::string(__TIME__);

    Dvar_RegisterNew("cm_showCollisionDepthTest", dvar_type::boolean, dvar_flags::saved, "Select whether to use depth test in collision surfaces display", v, l);

    v.integer = false;

    Dvar_RegisterNew("cm_onlyBounces", dvar_type::boolean, dvar_flags::none, "Only display surfaces which can be bounced", v, l);
    Dvar_RegisterNew("cm_onlyElevators", dvar_type::boolean, dvar_flags::none, "Only display surfaces which can be elevated", v, l);

    v.integer = false;
    Dvar_RegisterNew("cm_disableTriggers", dvar_type::boolean, dvar_flags::none, "Triggers will not have any effect", v, l);
    
    l.enumeration.stringCount = 3;
    l.enumeration.strings = entity_info;

    Dvar_RegisterNew("cm_entityInfo", dvar_type::enumeration, dvar_flags::saved, "Display entity information", v, l);
    v.integer = true;

    Dvar_RegisterNew("cm_ignoreNonColliding", dvar_type::boolean, dvar_flags::saved, "Don't display surfaces which don't have collisions", v, l);

    v.string = date.c_str();
    Dvar_RegisterNew("tool_version", dvar_type::string, dvar_flags::write_protected, date.c_str(), v, l);

    v.integer = false;

    Dvar_RegisterNew("cg_thirdPerson", dvar_type::boolean, dvar_flags::none, "Use third person view", v, l);

    l.value.min = -180;
    l.value.max = 360;
    v.value = 0;

    Dvar_RegisterNew("cg_thirdPersonAngle", dvar_type::value, dvar_flags::none, "The angle of the camera from the player in third person view", v, l);

    l.value.min = 0;
    l.value.max = 1024;
    v.value = 120;

    Dvar_RegisterNew("cg_thirdPersonRange", dvar_type::value, dvar_flags::none, "The range of the camera from the player in third person view", v, l);

    v.integer = false;
    Dvar_RegisterNew("pm_bounceFix", dvar_type::boolean, dvar_flags::none, "bounce more than once", v, l);
    Dvar_RegisterNew("pm_multiplayer", dvar_type::boolean, dvar_flags::none, "fps behaves the same way as it does in multiplayer", v, l);
    Dvar_RegisterNew("pm_disableEntityCollision", dvar_type::boolean, dvar_flags::none,
        "move through AI (friendlies and enemies) without colliding or being pushed. doors and script clips stay solid", v, l);

    Dvar_RegisterNew("pm_coordinates", dvar_type::boolean, dvar_flags::saved, "show player coordinates", v, l);
    Dvar_RegisterNew("pm_velocity", dvar_type::boolean, dvar_flags::saved, "show player velocity", v, l);
    Dvar_RegisterNew("pm_debug", dvar_type::boolean, dvar_flags::saved, "show debug information", v, l);

    l.enumeration.stringCount = 3;
    l.enumeration.strings = strafebot_modes;
    v.integer = 0; // disabled
    Dvar_RegisterNew("tas_strafebot", dvar_type::enumeration, dvar_flags::saved,
        "manual strafebot: 0 = disabled, 1 = any strafe keys, 2 = only W+A / W+D strafes (other keys leave the view alone)", v, l);
    v.integer = false;

    Dvar_RegisterNew("tas_strafebotFps", dvar_type::boolean, dvar_flags::saved,
        "manual strafebot: while airborne, switch com_maxfps to the frametime that gains the most speed (MP strafe assist, matters a lot with pm_multiplayer)", v, l);

    l.integer.min = 1;
    l.integer.max = 200;
    v.integer = 2;
    Dvar_RegisterNew("tas_strafebotMinMsec", dvar_type::integer, dvar_flags::saved, "tas_strafebotFps: shortest frametime it may pick (ms)", v, l);

    v.integer = 16;
    Dvar_RegisterNew("tas_strafebotMaxMsec", dvar_type::integer, dvar_flags::saved, "tas_strafebotFps: longest frametime it may pick (ms)", v, l);

    v.integer = false;
    Dvar_RegisterNew("tas_cgaz", dvar_type::boolean, dvar_flags::saved, "show the strafing HUD: acceleration bar (red), strafing helper bar (grey/green/yellow) and world axes bar", v, l);

    v.integer = true;
    Dvar_RegisterNew("tas_showPrediction", dvar_type::boolean, dvar_flags::saved, "show the predicted path (will be inaccurate with dynamic updates such as the RPG)", v, l);

    l.enumeration.stringCount = 3;
    l.enumeration.strings = timer_modes;
    v.integer = 0; // disabled
    Dvar_RegisterNew("tas_timer", dvar_type::enumeration, dvar_flags::saved,
        "show the time since the first input of tas_start: 0 = disabled, 1 = enabled, 2 = also list the triggers the player fires", v, l);

    v.string = "";
    Dvar_RegisterNew("tas_timerEnd", dvar_type::string, dvar_flags::saved,
        "targetname of the trigger that stops tas_timer (if empty, it only stops when the level ends)", v, l);

    v.integer = true;
    Dvar_RegisterNew("tas_velocity", dvar_type::boolean, dvar_flags::saved, "show the horizontal velocity during tas_start", v, l);

    l.integer.min = 0;
    l.integer.max = 2000;
    v.integer = 300;
    Dvar_RegisterNew("tas_cameraSmoothing", dvar_type::integer, dvar_flags::saved,
        "the camera follows the way the player takes during tas_start and not his view, smoothed over this many ms (0 = the player's own view). only changes the picture", v, l);

    l.integer.max = 60;
    v.integer = 15;
    Dvar_RegisterNew("tas_cameraPitch", dvar_type::integer, dvar_flags::saved,
        "how many degrees the camera of tas_cameraSmoothing looks down at least (0 = like the script)", v, l);

    v.integer = false;
    Dvar_RegisterNew("r_borderless", dvar_type::boolean, dvar_flags::saved, "Borderless fullscreen window at the monitor's native resolution when r_fullscreen is 0 (requires vid_restart)", v, l);

    //Dvar_RegisterNew("cm_experimental", dvar_type::boolean, dvar_flags::none, "Use experimental features", v, l);

    CG_CreatePermaHooks();

    // the game window already exists by the time the tool is injected, so recreate it
    if (Dvar_FindMalleableVar("r_borderless")->current.enabled && !Dvar_FindMalleableVar("r_fullscreen")->current.enabled)
        Cbuf_AddText("vid_restart\n");

    return;
}
void CG_Cleanup()
{
    CG_ReleaseHooks();
}
