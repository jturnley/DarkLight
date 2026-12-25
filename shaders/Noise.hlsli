// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.
// Adapted from Open Shaders' Common/Random.hlsli and Common/ValueNoise.hlsli.
#ifndef NOISE_HLSLI
#define NOISE_HLSLI

namespace Noise
{
	float InterleavedGradient(float2 pixel, uint frame)
	{
		pixel += float(frame % 16) * 0.0625 * float2(4.7526, 3.1914);
		return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
	}

	uint3 Pcg3d(uint3 v)
	{
		v = v * 1664525u + 1013904223u;

		v.x += v.y * v.z;
		v.y += v.z * v.x;
		v.z += v.x * v.y;

		v ^= v >> 16u;

		v.x += v.y * v.z;
		v.y += v.z * v.x;
		v.z += v.x * v.y;

		return v;
	}

	float LatticeValue(int3 lattice)
	{
		return float(Pcg3d(asuint(lattice)).x >> 8u) * (1.0 / 16777216.0);
	}

	float Value(float3 position)
	{
		int3 lattice = int3(floor(position));
		float3 blend = frac(position);
		blend = blend * blend * blend * (blend * (blend * 6.0 - 15.0) + 10.0);
		float front = lerp(
			lerp(LatticeValue(lattice), LatticeValue(lattice + int3(1, 0, 0)), blend.x),
			lerp(LatticeValue(lattice + int3(0, 1, 0)), LatticeValue(lattice + int3(1, 1, 0)), blend.x), blend.y);
		float back = lerp(
			lerp(LatticeValue(lattice + int3(0, 0, 1)), LatticeValue(lattice + int3(1, 0, 1)), blend.x),
			lerp(LatticeValue(lattice + int3(0, 1, 1)), LatticeValue(lattice + int3(1, 1, 1)), blend.x), blend.y);
		return lerp(front, back, blend.z);
	}
}

#endif  // NOISE_HLSLI
