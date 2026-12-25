# Dark Light

Turns draugr into Void Husks, wispmothers into Void Maidens and wisps into Void Motes: living darkness that absorbs the light around it,
stronger the higher the creature's level. Lights with the Negative flag become sources of darkness too.

## Requirements

- SKSE64 and Address Library for SKSE Plugins
- Community Shaders, or a fork such as Open Shaders
- [Shader Bridge](https://www.nexusmods.com/skyrimspecialedition/mods/204692) 0.2.0 or newer, for the black body of Void Maidens. Without it, and in
  VR, they are drawn as smoke
- SKSE Menu Framework (optional), for the settings in game. They are saved in `Data/SKSE/Plugins/DarkLight.json`

One DLL is made for Skyrim SE, AE and VR.

## How it works

- `src/World.cpp` wraps the game's world rendering: it gathers the darkness before and draws it after, when water, fire and spells are in the image.
- `src/Renderer.cpp` runs `shaders/DarkLightCS.hlsl` on the finished image. The shader is compiled into the DLL and changes no shader file.
- `data/Shaders/ShaderBridge/Packs/DarkLight.json` is the code Shader Bridge adds to the lighting shader. `src/Bridge.cpp` turns it on for a Maiden's meshes.
- Nothing in the save or in any plugin changes; names are replaced only while they are shown.

## Differences from the Open Shaders feature it came from

- Open Shaders' auto exposure does not know about the darkness, so it may brighten the rest of the picture a little when much of it is dark.

## Building

`build.cmd` builds the DLL and runs the offline tests. It needs Visual Studio 2022, vcpkg and CommonLibSSE-NG 19 in `extern/CommonLibSSE-NG`.
`python tools/package.py` puts the mod into `dist/Dark Light`.

## License

GPL-3.0-or-later with the Modding and Linking exceptions (`COPYING.txt`, `EXCEPTIONS.md`). Adapted from code written for Open Shaders.
`extern/ShaderBridge/ShaderBridgeAPI.h` is MIT, by miyata0105.
