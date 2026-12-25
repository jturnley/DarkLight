// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#pragma once

// Shader Bridge puts the pack Data\Shaders\ShaderBridge\Packs\DarkLight.json into the lighting shader. It makes a mesh pure black, in the lit
// image and in the G-buffer, while the constant buffer bound here says so.
namespace DarkLight::Bridge
{
	void Connect();
	// True when the lighting shader can draw black bodies this start.
	bool CanDrawBlack();

	/** @brief False once the shader suite's own shaders are switched off in game: its normals are stale and the game's plain shaders draw. */
	bool IsSuiteDrawing();
	void BeginWorld();
	void EndWorld();

	void ClearBlack();
	void AddBlack(const RE::BSGeometry* a_geometry);
}
