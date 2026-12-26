// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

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
		bool          linearScene = false;  // For suites whose scene target holds linear light
		bool          diagnostics = false;  // Only in the file: reports on a draw every few seconds, and takes over changes to the file while the game runs

		static Settings Get();
		static void     Set(const Settings& a_settings);
		static void     Load();
		static void     Save();
		/** @brief Loads the file again when it has changed. */
		static void     LoadChanges();
	};
}
