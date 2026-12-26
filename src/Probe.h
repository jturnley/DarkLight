// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#pragma once

#include "FrameData.h"

// Writes to the log what one draw of the darkness read and changed. Slow: only while Settings::diagnostics is on.
namespace DarkLight::Probe
{
	struct Inputs
	{
		ID3D11DeviceContext*       context;
		ID3D11Texture2D*           scene;
		ID3D11UnorderedAccessView* output;
		ID3D11ShaderResourceView*  depth;
		ID3D11Buffer*              gameConstants;
		ID3D11Buffer*              camera;
	};

	/** @brief Once per frame. True when this frame is to be reported, every few seconds. */
	bool IsDue();
	void BeforeDraw(const Inputs& a_inputs, const FrameData& a_frame, std::uint32_t a_width, std::uint32_t a_height);
	void AfterDraw(const Inputs& a_inputs);
}
