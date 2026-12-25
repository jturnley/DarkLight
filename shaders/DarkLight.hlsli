// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.
// Adapted from the Dark Light feature written for Open Shaders.
#ifndef __DARK_LIGHT_DEPENDENCY_HLSL__
#define __DARK_LIGHT_DEPENDENCY_HLSL__

#define EPSILON_DOT_CLAMP 1e-5
#define EPSILON_DIVISION 1e-6
#define EPSILON_DIVISION_COARSE 1e-4

namespace DarkLight
{
	static const float MinGlintRoughness = 0.1;
	static const float Pi = 3.14159265;

	float D_GGX(float roughness, float NdotH)
	{
		float a = roughness * roughness;
		float a2 = a * a;
		float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
		return a2 / (Pi * d * d);
	}

	/** @brief Darkness reaching a point, 1 at the source and 0 with zero slope at the radius. */
	float Falloff(float distanceToLight, float radius)
	{
		float ratio = saturate(distanceToLight / max(radius, 1.0));
		float window = 1.0 - ratio * ratio;
		return window * window;
	}

	/**
	 * @brief Darkness gathered along a view ray through the sphere, exact for a density of 1 - (r / radius)^2.
	 * @param lightPosition Sphere center relative to the ray's origin.
	 * @param rayDirection Normalized.
	 * @return 0 for a miss, 4/3 for the full diameter.
	 */
	float RayDensity(float3 lightPosition, float radius, float3 rayDirection, float rayLength)
	{
		radius = max(radius, 1.0);
		float closest = dot(lightPosition, rayDirection);
		float3 offset = lightPosition - rayDirection * closest;
		float missSq = dot(offset, offset) / (radius * radius);
		if (missSq >= 1.0)
			return 0.0;
		float halfChord = sqrt(1.0 - missSq);
		float start = clamp(-closest / radius, -halfChord, halfChord);
		float end = clamp((rayLength - closest) / radius, -halfChord, halfChord);
		return max(0.0, (1.0 - missSq) * (end - start) - (end * end * end - start * start * start) / 3.0);
	}

	/** @brief The GGX highlight of a point light, used as absorption: its unbounded peak only drives transmission closer to zero. */
	float GlintAbsorption(float3 normal, float3 toView, float3 toLight, float roughness)
	{
		float NdotL = saturate(dot(normal, toLight));
		float3 halfVector = toView + toLight;
		float lengthSq = dot(halfVector, halfVector);
		if (NdotL <= 0.0 || lengthSq < EPSILON_DOT_CLAMP)
			return 0.0;
		return D_GGX(max(roughness, MinGlintRoughness), saturate(dot(normal, halfVector * rsqrt(lengthSq)))) * NdotL;
	}

	/** @brief Vector from the nearest point of a capsule's axis to a point. */
	float3 FromCapsuleAxis(float3 position, float3 start, float3 end)
	{
		float3 axis = end - start;
		float along = saturate(dot(position - start, axis) / max(dot(axis, axis), EPSILON_DIVISION_COARSE));
		return position - (start + axis * along);
	}

	/** @brief Where a ray is inside a sphere: x entry, y exit, with y <= x for a miss. */
	float2 SphereInterval(float3 center, float radius, float3 rayDirection, float rayLength)
	{
		float closest = dot(center, rayDirection);
		float3 offset = center - rayDirection * closest;
		float halfChordSq = radius * radius - dot(offset, offset);
		if (halfChordSq <= 0.0)
			return 0.0;
		float halfChord = sqrt(halfChordSq);
		return float2(max(closest - halfChord, 0.0), min(closest + halfChord, rayLength));
	}

	/** @brief A glowing point: a bright core and a soft halo with a share of its brightness. */
	float Glow(float3 glowPosition, float radius, float halo, float3 rayDirection, float rayLength)
	{
		static const float MinAngularRadius = 0.0012;  // Keeps a distant one about a pixel wide
		static const float HaloWidth = 4.0;
		static const float SurfaceMargin = 3.0;  // It may sit this far under the surface it belongs to

		float along = dot(glowPosition, rayDirection);
		if (along <= 0.0 || along > rayLength + SurfaceMargin)
			return 0.0;
		radius = max(radius, along * MinAngularRadius);
		float miss = length(glowPosition - rayDirection * along) / radius;
		return exp(-miss * miss) + halo * exp(-miss * miss / (HaloWidth * HaloWidth));
	}
}

#endif  // __DARK_LIGHT_DEPENDENCY_HLSL__
