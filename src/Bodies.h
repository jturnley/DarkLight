// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#pragma once

#include "FrameData.h"

// Bodies of darkness that other plugins add through api/DarkLightAPI.h.
namespace DarkLight::Bodies
{
	/** @brief Lets every plugin add its bodies to this frame. */
	void Collect(const RE::NiPoint3& a_eye, float a_frameTime, FrameData& a_frame);
	/** @brief Tells the plugins that nothing is drawn until the next Collect. */
	void Stop();
	/** @brief Opens the interface. Until then other plugins get none, so they leave their creatures alone while this plugin is off. */
	void Enable();
}
