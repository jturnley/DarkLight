// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#pragma once

#include "FrameData.h"

#include "DarkLightAPI.h"

#include <algorithm>
#include <cmath>
#include <limits>

// Turns a body another plugin describes into what the shader reads. No game types, so that the offline tests can use it.
namespace DarkLight
{
	static_assert(DarkLightAPI::kMaxBodies == kMaxBodies && DarkLightAPI::kMaxCapsulesPerBody == kMaxCapsulesPerBody);

	/** @brief Adds a body to the frame. False when there is no room or a value is unusable; the frame is unchanged then. */
	inline bool AddBody(FrameData& a_frame, const DarkLightAPI::Body& a_body)
	{
		if (a_frame.bodyCount >= kMaxBodies || !a_body.capsules || a_body.capsuleCount == 0 || a_body.capsuleCount > kMaxCapsulesPerBody)
			return false;
		const auto usable = [](std::initializer_list<float> a_values) {
			return std::ranges::all_of(a_values, [](float a_value) { return std::isfinite(a_value) && a_value >= 0.0f; });
		};
		const auto isPoint = [](const float (&a_point)[3]) { return std::isfinite(a_point[0]) && std::isfinite(a_point[1]) && std::isfinite(a_point[2]); };
		if (!usable({ a_body.reach, a_body.strength, a_body.air, a_body.smokeReach, a_body.smokeDensity, a_body.glowRadius, a_body.glowHalo,
				a_body.glowColor[0], a_body.glowColor[1], a_body.glowColor[2] }))
			return false;
		if (std::ranges::any_of(a_body.glows, [&](const auto& a_glow) { return !isPoint(a_glow.position) || !usable({ a_glow.brightness }); }))
			return false;

		const auto      first = a_frame.bodyCount * kMaxCapsulesPerBody;
		constexpr float kUnbounded = std::numeric_limits<float>::max();
		float           low[3]{ kUnbounded, kUnbounded, kUnbounded };
		float           high[3]{ -kUnbounded, -kUnbounded, -kUnbounded };
		for (std::uint32_t i = 0; i < a_body.capsuleCount; ++i) {
			const auto& capsule = a_body.capsules[i];
			if (!isPoint(capsule.start) || !isPoint(capsule.end) || !usable({ capsule.radius }))
				return false;
			for (int axis = 0; axis < 3; ++axis) {
				low[axis] = std::min({ low[axis], capsule.start[axis] - capsule.radius, capsule.end[axis] - capsule.radius });
				high[axis] = std::max({ high[axis], capsule.start[axis] + capsule.radius, capsule.end[axis] + capsule.radius });
			}
			a_frame.capsules[first + i] = { { capsule.start[0], capsule.start[1], capsule.start[2] }, capsule.radius, { capsule.end[0], capsule.end[1], capsule.end[2] }, 0.0f };
		}

		auto& data = a_frame.bodies[a_frame.bodyCount++];
		data = {};
		data.center = { (low[0] + high[0]) * 0.5f, (low[1] + high[1]) * 0.5f, (low[2] + high[2]) * 0.5f };
		const float radius = std::hypot(high[0] - data.center.x, high[1] - data.center.y, high[2] - data.center.z);
		data.boundRadius = radius + a_body.reach;
		data.smokeRadius = radius + a_body.smokeReach;
		data.reach = a_body.reach;
		data.strength = a_body.strength;
		data.smokeReach = a_body.smokeReach;
		data.smokeDensity = a_body.smokeDensity;
		data.air = std::min(a_body.air, 1.0f);
		data.firstCapsule = first;
		data.capsuleCount = a_body.capsuleCount;
		data.solid = std::min(a_body.solid, 2u);
		data.glowColor = { a_body.glowColor[0], a_body.glowColor[1], a_body.glowColor[2] };
		data.glowRadius = a_body.glowRadius;
		data.glowHalo = a_body.glowHalo;
		for (std::uint32_t i = 0; i < DarkLightAPI::kMaxGlowsPerBody; ++i)
			data.glows[i] = { a_body.glows[i].position[0], a_body.glows[i].position[1], a_body.glows[i].position[2], a_body.glows[i].brightness };
		return true;
	}
}
