// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.
// The night on the player's own hands: the game draws them after everything else, so the main pass cannot dim them.
#include "Frame.hlsli"

cbuffer Hands : register(b0)
{
	float3 Transmission;  // What is left of the light, in the encoding of the scene target
	float Darkness;       // What that takes, for auto exposure: it must not judge the hands by the darkness of the world behind them
};

Texture2D<float> DepthTexture : register(t0);

RWTexture2D<float4> SceneColor : register(u0);
RWTexture2D<float> AbsorbedLight : register(u1);

static const float FirstPersonDepth = 16.5;  // As Open Shaders tells them from the world: nothing else comes this close to the camera

[numthreads(8, 8, 1)] void main(uint2 pixel : SV_DispatchThreadID) {
	float depth = DepthTexture[pixel];
	if (depth == Frame::FarPlaneDepth(0) || Frame::ToViewDepth(depth, 0) > FirstPersonDepth)
		return;
	float4 color = SceneColor[pixel];
	SceneColor[pixel] = float4(color.rgb * Transmission, color.a);
	AbsorbedLight[pixel] = Darkness;
}
