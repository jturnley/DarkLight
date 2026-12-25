#pragma once

#include "Settings.h"

namespace DarkLight
{
	enum class CreatureKind : std::uint8_t
	{
		kHumanoid,
		kDraugr,
		kWispmother,
		kWisp
	};
}

// Finds the creatures that are living darkness, hides or blackens their models and describes them for the shader.
// Everything runs on the thread that renders.
namespace DarkLight::Creatures
{
	/** @brief Updates the creatures near a_eye and writes them into a_frame. */
	void Collect(const Settings& a_settings, const RE::NiPoint3& a_eye, FrameData& a_frame);
	/** @brief Gives every creature its own look back. */
	void ReleaseAll();
	void ClearTargets();
	/** @brief Changes the actor under the crosshair, or else the nearest one, or changes it back. */
	void ToggleTarget(const RE::NiPoint3& a_eye);
}
