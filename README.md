# Replay Bot (Geode mod, GD 2.2091)

## Build
- Online: upload this folder to a GitHub repo, open Actions, run "Build", download the .geode file.
- Local: install the Geode CLI and SDK, then run `geode build`.

Put the .geode file in Geometry Dash's `geode/mods` folder.
Change `yourname` in mod.json to your own name.

## Keys (in a level, rebindable)
F6 record / stop, F7 play / stop, F8 slow, F9 frame advance, F10 step.

## Limits
Practice mode rewinds inputs to the checkpoint but does not restore extra
physics state, so some practice recordings may drift on playback.

## Clickbot
Put sounds (.wav, .ogg or .mp3) in the mod config folder, under clicks/<pack>/.
Names must start with "click" (press) or "release" (release), e.g. click1.wav.
Choose the pack in the mod settings.
