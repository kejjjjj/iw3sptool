# iw3sptool // a multipurpose tool for call of duty 4 singleplayer

![image](https://github.com/user-attachments/assets/00f2d991-b539-46ef-89be-ecba483e3d57)

![image](https://github.com/kejjjjj/iw3sptool/assets/108032666/d9c08f5e-47fc-4a8a-90e3-eb74a546b0f0)

## Features
- collision drawing
- map exporting 
- entity drawing
- thirdperson
- player movement modification
- strafing HUD and a strafebot
- borderless window
- Tool assisted speedrun

## Notes
- Only for cod4 singleplayer patch 1.5
- Demo playback isn't a part of this tool anymore, use [iw3sp_demofix](https://github.com/kejjjjj/iw3sp_demofix) for that

## Usage
- The .asi file goes to the "miles" folder located in the cod4 root directory
- All commands start with the following prefixes:
    - cm_ (clip map)
    - pm_ (player movement)
    - tas_ (tool assisted speedrun)
    - cg_thirdPerson
    - r_borderless
- cm_showCollisionFilter expects the name of a material (e.g. "clip") and using it without an argument will clear the render queue
- cm_showEntities expects the name of a classname (e.g. "trigger_multiple") and using it without an argument will clear the render queue
- you can include multiple arguments on cm_showCollisionFilter and cm_showEntities by using a space-separated list, (e.g. "clip caulk mantle")
- using the "all" argument on cm_showCollisionFilter and cm_showEntities will select *ALL* relevant items
- brushes are highlighted with green
- terrain brushmodels are highlighted with purple
- terrain is highlighted with blue
- entities and spawners are highlighted with red

![image](https://github.com/kejjjjj/iw3sptool/assets/108032666/75698826-97fb-4777-9cd7-b3da8009faf4)

## Commands

The settings marked with * go back to their default value when the game is closed.

### Collision and entities

| Command | Description |
| --- | --- |
| `cm_showCollisionFilter <materials>` | Show the brushes and terrain that use these materials |
| `cm_showEntities <classnames>` | Show the entities that have these classnames |
| `cm_mapexport` | Export the level to `cod4root\map_source\kej\<mapname>.map`: brushes, terrain patches, entities (triggers, spawners...), dynamic entities and static models |
| `cm_showCollision` | 0 = disabled, 1 = brushes, 2 = terrain, 3 = both |
| `cm_showCollisionPolyType` | 0 = edges, 1 = polygons, 2 = both |
| `cm_showCollisionPolyAlpha` | Transparency of the polygons (0 - 1) |
| `cm_showCollisionDist` | Maximum drawing distance |
| `cm_showCollisionDepthTest` | 0 = also show the surfaces that are behind walls |
| `cm_ignoreNonColliding` | Hide the surfaces that don't have collision |
| `cm_onlyBounces` * | Only show the surfaces that can be bounced |
| `cm_onlyElevators` * | Only show the sides of brushes where a standing player can elevate |
| `cm_entityInfo` | Show the fields of the entities selected with cm_showEntities. 1 = the most important ones, 2 = everything |
| `cm_disableTriggers` * | Triggers don't do anything |
| `cm_radiation_radius_scale` | Size of the actual radiation zone within the radius of the trigger |

### Player

| Command | Description |
| --- | --- |
| `pm_coordinates` | Show the position and view angles |
| `pm_velocity` | Show the velocity |
| `pm_debug` | Show how many vertices and indices the collision drawing uses |
| `pm_bounceFix` * | Bounce more than once |
| `pm_multiplayer` * | FPS affects the movement the same way as it does in multiplayer |
| `pm_disableEntityCollision` * | Move through friendlies and enemies. Doors and script clips stay solid |

### View

| Command | Description |
| --- | --- |
| `cg_thirdPerson` * | Third person view |
| `cg_thirdPersonAngle` * | Angle of the third person camera |
| `cg_thirdPersonRange` * | Distance of the third person camera |
| `r_borderless` | Borderless window at the monitor's native resolution. Needs `r_fullscreen 0` and a `vid_restart` |

### Strafing

| Command | Description |
| --- | --- |
| `tas_cgaz` | Strafing HUD. The bar above the crosshair shows how much speed you gain (right) or lose (left). In the bar below it, green is where you accelerate, yellow is turning more than what's optimal and grey doesn't accelerate. The lowest bar shows the world axes |
| `tas_strafebot` | Strafebot for normal gameplay. 1 = with any strafe keys, 2 = only with W+A and W+D |
| `tas_strafebotFps` | The strafebot also changes com_maxfps in the air to whatever gains the most speed. Matters the most with pm_multiplayer |
| `tas_strafebotMinMsec`, `tas_strafebotMaxMsec` | The shortest and longest frame in milliseconds that tas_strafebotFps can use |

### TAS playback

| Command | Description |
| --- | --- |
| `tas_load <script_name>` | Load a script and predict its path |
| `tas_start` | Play the loaded script |
| `tas_showPrediction` | Show the predicted path. It's inaccurate if something else moves the player (e.g. the RPG) |
| `tas_timer` | 1 = show the time since the first input, 2 = also list the triggers that the player activates |
| `tas_timerEnd <targetname>` | The trigger that stops the timer. If this is empty, the timer stops when the level ends |
| `tas_velocity` | Show the horizontal velocity during the playback |
| `tas_cameraSmoothing <ms>` | The camera shows where the player goes instead of every turn of the strafebot. Higher is calmer, 0 = the player's own view. This only changes the picture |
| `tas_cameraPitch <degrees>` | How much this camera looks down at least, so that you can see what's below the player. 0 = same as the script |

# TAS Script Tutorial

TAS scripts are saved as .json files under `cod4root\iw3sptool\tas`

1. Load a level and use `tas_load <script_name>` (without the .json)
2. Use `tas_start`. The script starts when the player stands still, and it stands still for the first 0.7 seconds
3. Press any of the movement keys to stop the script

Use `pm_disableEntityCollision 1` if friendlies or enemies get in the way.

## Example scripts

These are in the [examples](examples) folder. Copy them to `cod4root\iw3sptool\tas` to use them. The comments at the top of each file tell what has to be done before the run.

| Script | Description |
| --- | --- |
| [armada_29s](examples/armada_29s.json) | Charlie Don't Surf in 0:29.971. Edge slides, bounces, elevators and single long frames |
| [armada_rpg](examples/armada_rpg.json) | Charlie Don't Surf in 0:34.340. Picks up an RPG and uses it for a rocket jump. Needs a save where the RPG is in the right place |

There is a small script at the [end of this tutorial](#9-complete-example).

A TAS script is made up of a starting state and a list of **segments**. Each segment describes what the player does for a specific amount of time.

## 1. Basic structure

```json
{
    "startOrigin": [0, 0, 0],
    "startViewangles": [0, 0, 0],

    "segments": [
        {
            "duration": 1000,
            "forwardmove": 127
        }
    ]
}
```

Comments are supported, so you can document your scripts:

```json
{
    // Starting position
    "startOrigin": [0, 0, 0],

    "segments": [
        // Run forward for one second
        {
            "duration": 1000,
            "forwardmove": 127
        }
    ]
}
```

---

# 2. Segments

Each segment has a `duration` in milliseconds.

```json
{
    "duration": 1000,
    "forwardmove": 127
}
```

`1000` milliseconds = 1 second.

Segments run in order:

```json
"segments": [
    {
        "duration": 1000,
        "forwardmove": 127
    },
    {
        "duration": 500,
        "forwardmove": 0
    }
]
```

The player moves forward for one second, then stops for half a second.

---

# 3. Movement

Movement values range from `-127` to `127`.

### Forward/backward

```json
"forwardmove": 127
```

Move forward.

```json
"forwardmove": -127
```

Move backward.

### Left/right

```json
"rightmove": 127
```

Move right.

```json
"rightmove": -127
```

Move left.

You can combine them:

```json
{
    "duration": 1000,
    "forwardmove": 127,
    "rightmove": 127
}
```

This produces diagonal movement.

If a movement value is omitted, it defaults to zero.

---

# 4. Buttons

Buttons are specified as an array:

```json
"buttons": ["jump", "melee"]
```

Multiple buttons can be held at the same time.

The buttons are:

| Button            | Description     |
| ----------------- | --------------- |
| `attack`          | Fire weapon     |
| `melee`           | Melee attack    |
| `use`             | Activate/use    |
| `reload`          | Reload          |
| `jump`            | Jump            |
| `crouch`          | Crouch          |
| `prone`           | Go prone        |
| `sprint`          | Sprint          |
| `ads_hold`        | Hold ADS        |
| `ads_toggle_on`   | Toggle ADS on   |
| `ads_toggle_off`  | Toggle ADS off  |
| `lean_left`       | Lean left       |
| `lean_right`      | Lean right      |
| `steady_aim`      | Steady aim      |
| `frag`            | Frag grenade    |
| `special_grenade` | Special grenade |
| `crouch_hold`     | Hold crouch     |
| `prone_hold`      | Hold prone      |
| `no_input`        | No input        |

An empty array means no buttons are pressed:

```json
"buttons": []
```

---

# 5. View angles

Angles are controlled with the `angle` property:

```json
"angle": {
    "type": "absolute",
    "value": [pitch, yaw, roll]
}
```

The three values are:

```text
[pitch, yaw, roll]
```

## Absolute angles

`absolute` sets the view to a specific angle right away:

```json
{
    "duration": 500,
    "angle": {
        "type": "absolute",
        "value": [0, 90, 0]
    }
}
```

## Delta angles

`delta` rotates relative to the current view:

```json
{
    "duration": 500,
    "angle": {
        "type": "delta",
        "value": [0, 90, 0]
    }
}
```

This turns the view 90 degrees horizontally from its current direction. The turn is spread evenly over the duration of the segment.

## Strafebot

The strafebot is enabled through the angle type:

```json
"angle": {
    "type": "strafebot"
}
```

For directional strafebot movement, use:

```json
{
    "duration": 2000,
    "forwardmove": 127, 
    "rightmove": 127, //strafe to the right
    "angle": {
        "type": "strafebot"
    }
}
```

For forward strafebot movement, use:

```json
{
    "duration": 2000,
    "forwardmove": 127,
    "rightmove": 0,
    "angle": {
        "type": "strafebot"
    }
}
```

---

# 6. FPS

The `fps` property controls how frequently commands are generated.

The default is `250`:

```json
{
    "duration": 1000,
    "fps": 250,
    "forwardmove": 127
}
```

You can use another rate when necessary:

```json
"fps": 125
```

Every command lasts `1000 / fps` milliseconds (rounded down), so use durations that are a multiple of that. The rest of the duration is ignored.

---

# 7. Starting position and view

You can specify the starting position:

```json
"startOrigin": [100, 200, 50]
```

The position is:

```text
[X, Y, Z]
```

You can also specify the starting view:

```json
"startViewangles": [0, 90, 0]
```

Both properties are optional.

---

# 8. Weapons

Weapons are specified by their name:

```json
{
    "duration": 100,
    "weapon": "rpg"
}
```

You can also specify the off-hand weapon:

```json
{
    "duration": 100,
    "offhand": "beretta"
}
```

Both can be specified together:

```json
{
    "duration": 100,
    "weapon": "rpg",
    "offhand": "beretta"
}
```

If they aren't specified, the current weapon and off-hand weapon are preserved.

Use the weapon names recognized by the game. The player needs to have the weapon. Note that the RPGs dropped by enemies are called `rpg_player` and not `rpg`.

---

# 9. Complete example

```json
{
    // Starting state
    "startOrigin": [1200, 26125, 212],
    "startViewangles": [0, 90, 0],

    "segments": [
        // Sprint forward
        {
            "duration": 1000,
            "buttons": ["sprint"],
            "forwardmove": 127
        },

        // Jump while continuing forward
        {
            "duration": 500,
            "buttons": ["jump"],
            "forwardmove": 127
        },

        // Automatic air strafing to the right
        {
            "duration": 3000,
            "forwardmove": 127,
            "rightmove": 127,
            "angle": {
                "type": "strafebot"
            }
        },

        // Turn 90 degrees
        {
            "duration": 500,
            "angle": {
                "type": "delta",
                "value": [0, 90, 0]
            }
        },

        // Switch to the RPG
        {
            "duration": 1000,
            "weapon": "rpg"
        },

        // Fire
        {
            "duration": 1000,
            "weapon": "rpg",
            "buttons": ["attack"]
        }
    ]
}
```

# Building

- Visual Studio 2026 (v145 toolset). Build `Release | x86`
- [DirectX SDK (June 2010)](https://www.microsoft.com/en-us/download/details.aspx?id=6812)
- iw3sptool.asi goes to the `Release` folder. To build it straight into the game, set `CoD4Dir` to the cod4 root directory in `iw3sptool\iw3sptool.vcxproj.user`:

```xml
<PropertyGroup>
  <CoD4Dir>C:\Games\Call of Duty 4</CoD4Dir>
</PropertyGroup>
```
