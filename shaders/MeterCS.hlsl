// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.
// Adapted from the Dark Light feature written for Open Shaders.
// The picture as it would be without the darkness, for a shader suite's auto exposure: it would brighten the darkness away.

cbuffer Meter : register(b0)
{
	float2 UsedShare;  // Of the darkness texture
	float2 pad;
};

Texture2D<float4> Scene : register(t0);
Texture2D<float> Darkness : register(t1);

RWTexture2D<float4> Metered : register(u0);

static const float MaxMeteredDarkness = 5.0;
static const uint DeepDarknessStride = 8;  // One pixel in 64 still counts, or a screen full of darkness would freeze the adaptation

[numthreads(8, 8, 1)] void main(uint2 pixel : SV_DispatchThreadID) {
	uint2 size, sceneSize, darknessSize;
	Metered.GetDimensions(size.x, size.y);
	if (any(pixel >= size))
		return;
	Scene.GetDimensions(sceneSize.x, sceneSize.y);
	Darkness.GetDimensions(darknessSize.x, darknessSize.y);
	float2 uv = (float2(pixel) + 0.5) / float2(size);
	float darkness = Darkness[uint2(uv * UsedShare * float2(darknessSize))];
	float3 color = Scene[uint2(uv * float2(sceneSize))].rgb * exp(min(darkness, MaxMeteredDarkness));
	// There is nothing left to recover from the deepest darkness; black does not count.
	if (darkness >= MaxMeteredDarkness && any(pixel % DeepDarknessStride != 0))
		color = 0.0;
	Metered[pixel] = float4(min(color, 65000.0), 1.0);
}
