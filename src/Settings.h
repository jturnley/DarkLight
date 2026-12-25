#pragma once

#include "FrameData.h"

namespace DarkLight
{
	inline constexpr float         kMinRadius = 32.0f;
	inline constexpr float         kMaxRadius = 4096.0f;
	inline constexpr float         kMaxStrength = 20.0f;
	inline constexpr float         kMaxHaze = 4.0f;
	inline constexpr float         kMaxGlint = 4.0f;
	inline constexpr std::uint32_t kMaxShadowSteps = 32;
	inline constexpr float         kMaxShroudReach = 2000.0f;
	inline constexpr float         kMaxLevelGrowth = 50.0f;
	inline constexpr float         kMaxSmokeReach = 150.0f;
	inline constexpr float         kMaxSmokeDensity = 1.0f;
	inline constexpr float         kMaxEyeBrightness = 50.0f;

	struct Settings
	{
		bool          enabled = true;
		bool          useNegativeLights = true;
		bool          followPlayer = false;
		float         radius = 400.0f;
		float         strength = 4.0f;
		float         haze = 0.35f;
		float         directional = 0.5f;
		float         glint = 0.0f;
		std::uint32_t shadowSteps = 12;
		bool          shroudDraugr = true;
		bool          shroudWispmothers = true;
		bool          shroudWisps = true;
		float         shroudReach = 600.0f;
		float         shroudStrength = 1.5f;
		float         shroudLevelGrowth = 10.0f;
		float         smokeReach = 40.0f;
		float         smokeDensity = 0.12f;
		Float3        eyeColor{ 0.35f, 0.7f, 1.0f };
		float         eyeBrightness = 6.0f;
		bool          linearScene = false;  // For suites whose scene target holds linear light

		static Settings Get();
		static void     Set(const Settings& a_settings);
		static void     Load();
		static void     Save();
	};
}
