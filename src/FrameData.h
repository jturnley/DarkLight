#pragma once

#include <cstdint>

// The constants of shaders/DarkLightCS.hlsl. No game types, so that the offline tests can fill them too.
namespace DarkLight
{
	inline constexpr std::uint32_t kMaxLights = 16;
	inline constexpr std::uint32_t kMaxShrouds = 8;
	inline constexpr std::uint32_t kMaxCapsulesPerShroud = 12;
	inline constexpr std::uint32_t kMaxCapsules = kMaxShrouds * kMaxCapsulesPerShroud;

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

	struct LightData
	{
		Float3 position;
		float  radius;
		Float3 absorption;
		float  coreRadius;
	};

	struct ShroudData
	{
		Float3        center;
		float         boundRadius;
		Float4        eyes[2];
		float         eyeRadius;
		std::uint32_t firstCapsule;
		std::uint32_t capsuleCount;
		std::uint32_t blackBody;
		float         reachScale;
		float         smokeRadius;
		float         strengthScale;
		float         eyeHalo;
		float         airDarkness;
		Float3        pad;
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
		std::uint32_t shroudCount;
		float         absorptionScale;
		float         shroudReach;
		float         shroudStrength;
		float         smokeReach;
		float         smokeDensity;
		Float3        eyeColor;
		float         time;
		ShroudData    shrouds[kMaxShrouds];
		Capsule       capsules[kMaxCapsules];
		float         bufferSize[2];
		std::uint32_t hasNormals;
		std::uint32_t pad;
	};
	static_assert(sizeof(LightData) == 32);
	static_assert(sizeof(ShroudData) == 96);
	static_assert(sizeof(Capsule) == 32);
	static_assert(sizeof(FrameData) == kMaxLights * sizeof(LightData) + 64 + kMaxShrouds * sizeof(ShroudData) + kMaxCapsules * sizeof(Capsule) + 16);
}
