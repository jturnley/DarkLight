// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.
// Adapted from the Dark Light feature written for Open Shaders.
#include "DarkLight.hlsli"
#include "Frame.hlsli"
#include "Noise.hlsli"

#define MAX_DARK_LIGHTS 16
#define MAX_BODIES 8
#define MAX_BODY_CAPSULES 96

struct DarkLightData
{
	float3 Position;
	float Radius;
	float3 Absorption;
	float CoreRadius;  // Room taken by whatever carries the source, which must not block it
};

struct BodyData
{
	float3 Center;
	float BoundRadius;  // Holds the body and the darkness it casts
	float4 Glows[2];    // World position, brightness
	float3 GlowColor;
	float GlowRadius;
	float Reach;
	float Strength;
	float SmokeReach;
	float SmokeDensity;
	uint FirstCapsule;
	uint CapsuleCount;
	uint Solid;         // 1: a black mesh fills the shape. 2: pure darkness, without a core or smoke
	float SmokeRadius;  // Holds the body and its smoke
	float GlowHalo;     // Share of the brightness in the soft light around a glowing point
	float Air;          // Fades to 0 while the body is out of sight, or it would darken the air through walls
	float2 pad;
};

struct BodyCapsule
{
	float3 Start;
	float Radius;
	float3 End;
	float pad;
};

cbuffer DarkLightFrame : register(b0)
{
	DarkLightData Lights[MAX_DARK_LIGHTS];
	uint LightCount;
	float Haze;
	float Directional;
	float Glint;
	uint ShadowSteps;
	uint FrameIndex;
	uint BodyCount;
	float AbsorptionScale;  // Converts absorption of linear light to the encoding of the scene target
	float Time;
	float3 Night;  // Light taken from the whole picture, the sky included
	BodyData Bodies[MAX_BODIES];
	BodyCapsule Capsules[MAX_BODY_CAPSULES];
	float2 BufferSize;
	uint HasNormals;  // The shader suite's normals and gloss are bound; without them normals come from depth
	float NightClearing;  // The night is thin up to this distance from the camera; 0 for none
};

Texture2D<float> DepthTexture : register(t0);
Texture2D<unorm float3> NormalRoughnessTexture : register(t1);

RWTexture2D<float4> SceneColor : register(u0);
RWTexture2D<float> AbsorbedLight : register(u1);  // For auto exposure, see MeterCS.hlsl

static const float SkyRayLength = 1e6;
static const float MinAbsorption = 1e-4;
static const float MinSourceGap = 0.1;      // Share of the way to the source that is not traced
static const float ShadowBias = 0.01;       // Share of the view depth ignored as self-occlusion
static const float ShadowThickness = 48.0;  // Assumed depth of an occluder, in game units

float LoadViewDepth(float2 uv, uint eye)
{
	float2 pixel = Frame::FromEyeUV(uv, eye) * DynamicResolutionParams1.xy * BufferSize;
	return Frame::ToViewDepth(DepthTexture[uint2(pixel)], eye);
}

float3 DecodeNormal(float2 encoded)
{
	encoded = encoded * 2.0 - 1.0;
	float3 normal = float3(encoded, 1.0 - abs(encoded.x) - abs(encoded.y));
	float fold = saturate(-normal.z);
	normal.xy += normal.xy >= 0.0 ? -fold : fold;
	return -normalize(normal);
}

/** @brief Camera-relative position of the nearer neighbor on one axis, so that a normal does not span an edge. */
float3 GetDepthEdge(float2 uv, float3 position, float2 texel, uint eye)
{
	float2 low = uv - texel, high = uv + texel;
	float3 before = Frame::Unproject(low, DepthTexture[uint2(Frame::FromEyeUV(saturate(low), eye) * DynamicResolutionParams1.xy * BufferSize)], eye);
	float3 after = Frame::Unproject(high, DepthTexture[uint2(Frame::FromEyeUV(saturate(high), eye) * DynamicResolutionParams1.xy * BufferSize)], eye);
	float3 toBefore = position - before, toAfter = after - position;
	return dot(toBefore, toBefore) < dot(toAfter, toAfter) ? toBefore : toAfter;
}

/** @brief World-space normal in xyz, roughness in w. */
float4 GetSurface(uint2 pixel, float2 uv, float3 position, uint eye)
{
	float4 result;
	[branch] if (HasNormals)
	{
		float3 surface = NormalRoughnessTexture[pixel];
		result = float4(normalize(mul((float3x3)CameraViewInverse[eye], DecodeNormal(surface.xy))), 1.0 - surface.z);
	}
	else
	{
		float2 texel = float2(EYES, 1) / (DynamicResolutionParams1.xy * BufferSize);
		float3 normal = cross(GetDepthEdge(uv, position, float2(texel.x, 0.0), eye), GetDepthEdge(uv, position, float2(0.0, texel.y), eye));
		normal *= rsqrt(max(dot(normal, normal), 1e-20));
		result = float4(dot(normal, position) > 0.0 ? -normal : normal, 1.0);
	}
	return result;
}

/** @brief Share of the darkness that reaches a surface past on-screen objects. */
float GetScreenSpaceVisibility(float3 position, float3 lightPosition, float coreRadius, float noise, uint eye)
{
	float lightDistance = length(lightPosition - position);
	float tracedShare = 1.0 - max(MinSourceGap, coreRadius / max(lightDistance, EPSILON_DIVISION));
	if (tracedShare <= 0.0)
		return 1.0;
	float3 start = Frame::WorldToView(position, eye);
	float3 step = (Frame::WorldToView(lightPosition, eye) - start) * tracedShare / float(ShadowSteps);
	float nearPlane = Frame::NearPlaneDistance(eye);
	[loop] for (uint i = 0; i < ShadowSteps; i++)
	{
		float3 samplePosition = start + step * (float(i) + noise);
		if (samplePosition.z <= nearPlane)
			return 1.0;
		float2 uv = Frame::ViewToUV(samplePosition, eye);
		if (any(uv != saturate(uv)))
			return 1.0;
		float gap = samplePosition.z - LoadViewDepth(uv, eye);
		if (gap > samplePosition.z * ShadowBias && gap < ShadowThickness)
			return 0.0;
	}
	return 1.0;
}

static const uint SmokeSteps = 32;
static const float CoreDensity = 0.6;       // Absorption per game unit inside the body
static const float SmokeNoiseScale = 0.09;  // Wisps per game unit
static const float SmokeSpeed = 0.35;       // Outward flow cycles per second
static const float SmokeTravel = 22.0;      // Game units a wisp moves outward in one cycle
static const float OpaqueAbsorption = 12.0;
static const uint PureDarkness = 2;
static const float ClearingShare = 0.35;  // Of the night, close to somebody who carries a light
static const float BodyAirDensity = 0.4;   // Darkness of the air around a body, relative to a placed source
static const float BodyCoreRadius = 24.0;  // Cloth and limbs around the body that must not block its own darkness

/** @brief Distance to a body, negative inside, and the direction away from it. */
float GetBodyDistance(float3 position, BodyData body, out float3 outward)
{
	float nearest = 1e6;
	outward = float3(0.0, 0.0, 1.0);
	[loop] for (uint i = body.FirstCapsule; i < body.FirstCapsule + body.CapsuleCount; i++)
	{
		float3 offset = DarkLight::FromCapsuleAxis(position, Capsules[i].Start, Capsules[i].End);
		float axisDistance = length(offset);
		if (axisDistance - Capsules[i].Radius < nearest) {
			nearest = axisDistance - Capsules[i].Radius;
			outward = offset / max(axisDistance, EPSILON_DIVISION_COARSE);
		}
	}
	return nearest;
}

/** @brief Wisps that stream away from the body; two half-cycle layers hide the restart of each. */
float GetStreamingNoise(float3 position, float3 outward)
{
	float cycle = Time * SmokeSpeed;
	float2 phase = frac(float2(cycle, cycle + 0.5));
	float first = Noise::Value((position - outward * phase.x * SmokeTravel) * SmokeNoiseScale);
	float second = Noise::Value((position - outward * phase.y * SmokeTravel) * SmokeNoiseScale + 37.0);
	return lerp(first, second, abs(2.0 * phase.x - 1.0));
}

/** @brief Darkness of the body and its smoke along a view ray. */
float GetSmokeAbsorption(BodyData body, float3 origin, float3 rayDirection, float rayLength, float noise)
{
	float2 interval = DarkLight::SphereInterval(body.Center - origin, body.SmokeRadius, rayDirection, rayLength);
	if (interval.y <= interval.x)
		return 0.0;
	float reach = max(body.SmokeReach, 1.0);
	float stepLength = (interval.y - interval.x) / float(SmokeSteps);
	float absorption = 0.0;
	[loop] for (uint i = 0; i < SmokeSteps && absorption < OpaqueAbsorption; i++)
	{
		float3 position = origin + rayDirection * (interval.x + (float(i) + noise) * stepLength);
		float3 outward;
		float bodyDistance = GetBodyDistance(position, body, outward);
		if (body.Solid == PureDarkness) {
			// Nothing is there but missing light: deepest at the skin and inside, and gone without an edge.
			float fade = saturate(1.0 - max(bodyDistance, 0.0) / reach);
			absorption += body.SmokeDensity * fade * fade * stepLength;
		} else if (bodyDistance <= 0.0) {
			// A black mesh fills a solid body; for others the capsules stand in for it.
			absorption += (body.Solid ? body.SmokeDensity : CoreDensity) * stepLength;
		} else if (bodyDistance < reach) {
			float fade = 1.0 - bodyDistance / reach;
			float wisps = saturate(2.2 * GetStreamingNoise(position, outward) - 0.4);
			absorption += body.SmokeDensity * fade * fade * lerp(wisps, 1.0, fade * fade) * stepLength;
		}
	}
	return absorption;
}

/** @brief Light of a body's glowing points, dimmed by the smoke of other bodies in front of them. */
float3 GetGlow(uint bodyIndex, float3 cameraPosition, float3 rayDirection, float rayLength, float noise)
{
	BodyData body = Bodies[bodyIndex];
	float glow = 0.0;
	[unroll] for (uint i = 0; i < 2; i++)
		glow += body.Glows[i].w * DarkLight::Glow(body.Glows[i].xyz - cameraPosition, body.GlowRadius, body.GlowHalo, rayDirection, rayLength);
	[branch] if (glow > MinAbsorption)
	{
		float glowDistance = min(rayLength, dot(body.Glows[0].xyz - cameraPosition, rayDirection));
		float absorption = 0.0;
		[loop] for (uint other = 0; other < BodyCount; other++)
		{
			if (other != bodyIndex)
				absorption += GetSmokeAbsorption(Bodies[other], cameraPosition, rayDirection, glowDistance, noise);
		}
		glow *= exp(-absorption);
	}
	return glow * body.GlowColor;
}

[numthreads(8, 8, 1)] void main(uint2 pixel : SV_DispatchThreadID) {
	float2 uv = (float2(pixel) + 0.5) / BufferSize * DynamicResolutionParams2.xy;
	if (any(uv >= 1.0))
		return;
	uint eye = Frame::GetEye(uv);
	uv = Frame::ToEyeUV(uv, eye);

	float depth = DepthTexture[pixel];
	bool isSky = depth == Frame::FarPlaneDepth(eye);
	float3 position = Frame::Unproject(uv, depth, eye);
	float surfaceDistance = length(position);
	float3 rayDirection = position / max(surfaceDistance, EPSILON_DIVISION);
	float rayLength = isSky ? SkyRayLength : surfaceDistance;

	float4 surfaceData = GetSurface(pixel, uv, position, eye);
	float3 normal = surfaceData.xyz;
	float roughness = surfaceData.w;
	// Both eyes get the same noise for the same place on their screen.
	float2 noisePixel = float2(pixel) - float2(0.5 * float(eye) * DynamicResolutionParams1.x * BufferSize.x, 0.0);
	float noise = Noise::InterleavedGradient(noisePixel, FrameIndex);

	float3 absorption = 0.0;
	[loop] for (uint i = 0; i < LightCount; i++)
	{
		DarkLightData light = Lights[i];
		float3 lightPosition = light.Position - CameraPosAdjust[eye].xyz;
		float amount = Haze * DarkLight::RayDensity(lightPosition, light.Radius, rayDirection, rayLength);

		float3 toLight = lightPosition - position;
		float lightDistance = length(toLight);
		[branch] if (!isSky && lightDistance < light.Radius)
		{
			toLight /= max(lightDistance, EPSILON_DIVISION);
			float surface = lerp(1.0, saturate(dot(normal, toLight)), Directional);
			surface += Glint * DarkLight::GlintAbsorption(normal, -rayDirection, toLight, roughness);
			surface *= DarkLight::Falloff(lightDistance, light.Radius);
			[branch] if (ShadowSteps > 0 && surface > MinAbsorption)
				surface *= GetScreenSpaceVisibility(position, lightPosition, light.CoreRadius, noise, eye);
			amount += surface;
		}
		absorption += light.Absorption * amount;
	}

	float3 cameraPosition = CameraPosAdjust[eye].xyz;
	float3 worldPosition = position + cameraPosition;
	float3 glow = 0.0;
	float overlap = 0.0;
	[loop] for (uint bodyIndex = 0; bodyIndex < BodyCount; bodyIndex++)
	{
		BodyData body = Bodies[bodyIndex];
		absorption += GetSmokeAbsorption(body, cameraPosition, rayDirection, rayLength, noise);
		glow += GetGlow(bodyIndex, cameraPosition, rayDirection, rayLength, noise);

		float cast = body.Air * BodyAirDensity * Haze * body.Strength * DarkLight::RayDensity(body.Center - cameraPosition, body.Reach, rayDirection, rayLength);

		float3 fromCenter = worldPosition - body.Center;
		[branch] if (!isSky && dot(fromCenter, fromCenter) < body.BoundRadius * body.BoundRadius)
		{
			float3 outward;
			float bodyDistance = max(GetBodyDistance(worldPosition, body, outward), 0.0);
			float surface = body.Strength * DarkLight::Falloff(bodyDistance, body.Reach) * lerp(1.0, saturate(dot(normal, -outward)), Directional);
			[branch] if (ShadowSteps > 0 && surface > MinAbsorption)
				surface *= GetScreenSpaceVisibility(position, position - outward * bodyDistance, BodyCoreRadius, noise, eye);
			cast += surface;
		}
		cast *= cast;
		overlap += cast * cast;
	}

	// Overlapping bodies darken little more than the strongest one, or a group would black out everything.
	// A light close by keeps off the night and what bodies cast, but not the bodies themselves.
	float thinned = NightClearing > 0.0 && !isSky ? lerp(ClearingShare, 1.0, smoothstep(0.3 * NightClearing, NightClearing, surfaceDistance)) : 1.0;
	absorption += (Night + sqrt(sqrt(overlap))) * thinned;

	AbsorbedLight[pixel] = -log(max(dot(exp(-absorption), float3(0.2126, 0.7152, 0.0722)), 1e-6));
	if (all(glow < MinAbsorption) && all(absorption < MinAbsorption))
		return;

	float4 color = SceneColor[pixel];
	color.rgb *= exp(-absorption * AbsorptionScale);
	color.rgb += pow(max(glow, 0.0), AbsorptionScale);
	SceneColor[pixel] = color;
}
