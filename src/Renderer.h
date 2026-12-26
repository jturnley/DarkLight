// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#pragma once

#include "FrameData.h"

// Dims the finished world image: a compute pass over the game's main target, after everything in the world is drawn.
namespace DarkLight::Renderer
{
	// Where Community Shaders and its forks keep view-space normals (octahedral) and gloss.
	inline constexpr auto kNormalGloss = RE::RENDER_TARGETS::kRAWINDIRECT_DOWNSCALED;

	ID3D11Device*        GetDevice();
	ID3D11DeviceContext* GetContext();

	/** @brief True when the shader and the game's targets are there. Nothing may be hidden while they are not. */
	bool IsReady();
	/** @brief Draws the darkness in a_frame. Fills in what depends on the targets. False when the game's targets cannot be used. */
	bool Draw(FrameData& a_frame, bool a_report);
	/** @brief The night of the frame last drawn, on the player's hands. Call right after the game has drawn them. */
	void DrawHands(const FrameData& a_frame);
}
