// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#pragma once

#include <cstdint>

// The constants of shaders/DarkLightCS.hlsl. No game types, so that the offline tests can fill them too.
namespace DarkLight
{
	inline constexpr std::uint32_t kMaxLights = 16;
	inline constexpr std::uint32_t kMaxBodies = 8;
	inline constexpr std::uint32_t kMaxCapsulesPerBody = 12;
	inline constexpr std::uint32_t kMaxCapsules = kMaxBodies * kMaxCapsulesPerBody;

	struct Float3
	{
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
	};

	struct Float4
	{
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
		float w = 0.0f;
	};

	inline constexpr float kClearingShare = 0.35f;  // ClearingShare of the shader: what is left of the night close to somebody who carries a light

	struct LightData
	{
		Float3 position;
		float  radius;
		Float3 absorption;
		float  coreRadius;
	};

	struct BodyData
	{
		Float3        center;
		float         boundRadius;  // Holds the body and the darkness it casts
		Float4        glows[2];
		Float3        glowColor;
		float         glowRadius;
		float         reach;
		float         strength;
		float         smokeReach;
		float         smokeDensity;
		std::uint32_t firstCapsule;
		std::uint32_t capsuleCount;
		std::uint32_t solid;
		float         smokeRadius;  // Holds the body and its smoke
		float         glowHalo;
		float         air;
		float         pad[2];
	};

	struct Capsule
	{
		Float3 start;
		float  radius;
		Float3 end;
		float  pad;
	};

	struct FrameData
	{
		LightData     lights[kMaxLights];
		std::uint32_t lightCount;
		float         haze;
		float         directional;
		float         glint;
		std::uint32_t shadowSteps;
		std::uint32_t frameIndex;
		std::uint32_t bodyCount;
		float         absorptionScale;
		float         time;
		Float3        night;  // Light taken from the whole picture, the sky included
		BodyData      bodies[kMaxBodies];
		Capsule       capsules[kMaxCapsules];
		float         bufferSize[2];
		std::uint32_t hasNormals;
		float         nightClearing;  // The night is thin up to this distance from the camera; 0 for none
	};
	static_assert(sizeof(LightData) == 32);
	static_assert(sizeof(BodyData) == 112);
	static_assert(sizeof(Capsule) == 32);
	static_assert(sizeof(FrameData) == kMaxLights * sizeof(LightData) + 48 + kMaxBodies * sizeof(BodyData) + kMaxCapsules * sizeof(Capsule) + 16);
}
