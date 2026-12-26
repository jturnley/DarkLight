# Dark Light

Darkness as a light source: it absorbs the light around it, ambient light, reflections, fire and water included. Lights with the Negative flag
become sources of darkness, and other mods can add bodies of darkness: shapes of smoke and shadow with glowing points, or meshes drawn pure
black. It changes no creature by itself; [Terrors of the Void](https://github.com/jturnley/TerrorsOfTheVoid), a separate mod, does that with it.

> **Early version.** Tested in game on one Skyrim AE setup with Open Shaders. Skyrim SE and VR have not been tested yet.

Download: [Dark Light on Nexus Mods](https://www.nexusmods.com/skyrimspecialedition/mods/205332)

## Requirements

- SKSE64 and Address Library for SKSE Plugins
- Community Shaders, or a fork such as Open Shaders
- [Shader Bridge](https://www.nexusmods.com/skyrimspecialedition/mods/204692) 0.3.0 or newer. It draws meshes pure black for other mods. Not needed in VR, where that feature is off
- SKSE Menu Framework (optional), for the settings in game. They are saved in `Data/SKSE/Plugins/DarkLight.json`

One DLL is made for Skyrim SE, AE and VR.

## How it works

- `src/World.cpp` wraps the game's world rendering: it gathers the darkness before and draws it after, when water, fire and spells are in the image.
- `src/Renderer.cpp` runs `shaders/DarkLightCS.hlsl` on the finished image. The shader is compiled into the DLL and changes no shader file.
- `data/Shaders/ShaderBridge/Packs/DarkLight.json` is the code Shader Bridge adds to the lighting shader. `src/Bridge.cpp` turns it on for the
  meshes other mods ask for.
- `src/Bodies.cpp` is the other end of the interface below.
- Nothing in the save or in any plugin changes.

## For other mods

`api/DarkLightAPI.h` is the interface: copy it into an SKSE plugin, register two callbacks, and add bodies of darkness every frame. At most 8 are
drawn at once.

[Terrors of the Void](https://github.com/jturnley/TerrorsOfTheVoid) is a complete example with source: `src/Creatures.cpp` hands its creatures and
attacks to Dark Light and turns day into night with `DimWorld`.

## Differences from the Open Shaders feature it came from

- Auto exposure is shown the picture without the darkness, as in the original, but the plugin finds the exposure pass by what it writes. If a
  shader suite meters the picture in another way, it may brighten the darkness.

## Building

`build.cmd` builds the DLL and runs the offline tests. It needs Visual Studio 2022, vcpkg and
[CommonLibSSE-NG](https://github.com/alandtse/CommonLibSSE-NG) 19.0.0, cloned with its submodules into `extern/CommonLibSSE-NG`.
`python tools/package.py` puts the mod into `dist/Dark Light`.

## License

[GPL-3.0](COPYING.txt) WITH [Modding Exception AND GPL-3.0 Linking Exception (with Corresponding Source)](EXCEPTIONS.md), the license of
[Community Shaders](https://github.com/community-shaders/skyrim-community-shaders). The Modded Code is Skyrim and its variants; the Modding
Libraries are SKSE and CommonLib and its variants.

Adapted from code written for [Open Shaders](https://github.com/alandtse/open-shaders), a fork of Community Shaders.

- `extern/ShaderBridge/ShaderBridgeAPI.h` is MIT, by miyata0105.
- `extern/SKSEMenuFramework/SKSEMenuFramework.h` is from [SKSE Menu Framework](https://github.com/QTR-Modding/SKSE-Menu-Framework-3), GPL-3.0.
