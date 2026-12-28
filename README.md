# Simple Mode

Brings back how Stormworks 0.10 played with Advanced Vehicles turned off: power and fluid are sent along
logic wires, with no pipes.

Needs Stormworks 1.15.33. On any other version the mod turns itself off.

## Use

The new game screen has an "Advanced Mode" checkbox next to the world seed. It is ticked by default.
Untick it to make a simple world.

In a simple world:

- The logic tool has Power and Fluid buttons. A wire between two power or two fluid nodes joins them as if
  a pipe ran between them.
- The Electric button is greyed out.
- Vehicle damage and engine overheating are off. Infinite electric, fuel and ammo are on.
- Pipes and other advanced-only parts are not listed in the block menu.

In an advanced world the game plays as usual, with the Power and Fluid buttons greyed out.

## Limits

- Multiplayer is not supported yet: players who join are not told the world's mode.
- Worlds made without the mod count as advanced.
- Advanced-only parts already on a vehicle are not removed.
- Engines still show the nodes that only matter with Advanced Vehicles.

## What the mod changes

- Hooks game functions for the pipe networks, the logic tool, the new game screen, world loading and the
  block menu.
- Changes four instructions in memory so the editor draws power and fluid nodes and wires.
- Adds `advanced_vehicles` to `<difficulty_settings>` in a world's `scene.xml`, through the game's own
  save code. This is where 0.10 kept it.

The mod uses no network and writes no files of its own.
