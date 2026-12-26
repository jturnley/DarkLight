// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#pragma once

// Keeps the auto exposure of Open Shaders and its kin from brightening the darkness away: the pass that meters the picture is shown it without the darkness.
namespace DarkLight::Exposure
{
	/** @brief Call once the game's renderer exists. */
	void Install();
	/** @brief Where the darkness shader writes the light absorbed at each pixel, as large as the scene. Null when it cannot be made. */
	ID3D11UnorderedAccessView* GetDarkness(const D3D11_TEXTURE2D_DESC& a_scene);
	/** @brief The darkness of this frame is drawn, into this share of the texture. */
	void SetDrawn(float a_usedWidth, float a_usedHeight);
	/** @brief A new frame, so far without darkness. */
	void Clear();
}
