// Dark Light - Copyright (C) 2026 Saint. GPL-3.0-or-later; adapted from the Dark Light feature written for Open Shaders.
#include "DarkLight.hlsli"
#include "Frame.hlsli"
#include "Noise.hlsli"

#define MAX_DARK_LIGHTS 16
#define MAX_SHROUDS 8
#define MAX_SHROUD_CAPSULES 96

struct DarkLightData
{
	float3 Position;
	float Radius;
	float3 Absorption;
	float CoreRadius;  // Room taken by whatever carries the source, which must not block it
};

struct ShroudData
{
	float3 Center;
	float BoundRadius;
	float4 Eyes[2];  // World position, brightness
	float EyeRadius;
	uint FirstCapsule;
	uint CapsuleCount;
	uint BlackBody;
	float ReachScale;
	float SmokeRadius;  // Bounds the body and its smoke; BoundRadius also covers the darkness it casts
	float StrengthScale;
	float EyeHalo;  // Share of the eyes' brightness in the glow around them
	float AirDarkness;  // Fades to 0 while the creature is out of sight, or it would darken the air through walls
	float3 pad;
};

struct ShroudCapsule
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
	uint ShroudCount;
	float AbsorptionScale;  // Converts absorption of linear light to the encoding of the scene target
	float ShroudReach;
	float ShroudStrength;
	float SmokeReach;
	float SmokeDensity;
	float3 EyeColor;
	float Time;
	ShroudData Shrouds[MAX_SHROUDS];
	ShroudCapsule Capsules[MAX_SHROUD_CAPSULES];
	float2 BufferSize;
	uint HasNormals;  // The shader suite's normals and gloss are bound; without them normals come from depth
	uint framePad;
};

Texture2D<float> DepthTexture : register(t0);
Texture2D<unorm float3> NormalRoughnessTexture : register(t1);

RWTexture2D<float4> SceneColor : register(u0);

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
static const float ShroudAirDensity = 0.4;   // Darkness of the air around a creature, relative to a placed source
static const float ShroudCoreRadius = 24.0;  // Cloth and limbs around the body that must not block its own darkness

/** @brief Distance to a shroud's body, negative inside, and the direction away from it. */
float GetBodyDistance(float3 position, ShroudData shroud, out float3 outward)
{
	float nearest = 1e6;
	outward = float3(0.0, 0.0, 1.0);
	[loop] for (uint i = shroud.FirstCapsule; i < shroud.FirstCapsule + shroud.CapsuleCount; i++)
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
float GetSmokeAbsorption(ShroudData shroud, float3 origin, float3 rayDirection, float rayLength, float noise)
{
	float2 interval = DarkLight::SphereInterval(shroud.Center - origin, shroud.SmokeRadius, rayDirection, rayLength);
	if (interval.y <= interval.x)
		return 0.0;
	float reach = max(SmokeReach * shroud.ReachScale, 1.0);
	float stepLength = (interval.y - interval.x) / float(SmokeSteps);
	float absorption = 0.0;
	[loop] for (uint i = 0; i < SmokeSteps && absorption < OpaqueAbsorption; i++)
	{
		float3 position = origin + rayDirection * (interval.x + (float(i) + noise) * stepLength);
		float3 outward;
		float bodyDistance = GetBodyDistance(position, shroud, outward);
		if (bodyDistance <= 0.0) {
			// A black body is drawn from its real mesh, so its capsules only stand in for hidden ones.
			absorption += (shroud.BlackBody ? SmokeDensity : CoreDensity) * stepLength;
		} else if (bodyDistance < reach) {
			float fade = 1.0 - bodyDistance / reach;
			float wisps = saturate(2.2 * GetStreamingNoise(position, outward) - 0.4);
			absorption += SmokeDensity * fade * fade * lerp(wisps, 1.0, fade * fade) * stepLength;
		}
	}
	return absorption;
}

/** @brief Glow of a shroud's eyes, dimmed by the smoke of other shrouds in front of them. */
float GetEyeGlow(uint shroudIndex, float3 cameraPosition, float3 rayDirection, float rayLength, float noise)
{
	ShroudData shroud = Shrouds[shroudIndex];
	float glow = 0.0;
	[unroll] for (uint eye = 0; eye < 2; eye++)
		glow += shroud.Eyes[eye].w * DarkLight::EyeGlow(shroud.Eyes[eye].xyz - cameraPosition, shroud.EyeRadius, shroud.EyeHalo, rayDirection, rayLength);
	[branch] if (glow > MinAbsorption)
	{
		float eyeDistance = min(rayLength, dot(shroud.Eyes[0].xyz - cameraPosition, rayDirection));
		float absorption = 0.0;
		[loop] for (uint other = 0; other < ShroudCount; other++)
		{
			if (other != shroudIndex)
				absorption += GetSmokeAbsorption(Shrouds[other], cameraPosition, rayDirection, eyeDistance, noise);
		}
		glow *= exp(-absorption);
	}
	return glow;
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
	float eyeGlow = 0.0;
	float overlap = 0.0;
	[loop] for (uint shroudIndex = 0; shroudIndex < ShroudCount; shroudIndex++)
	{
		ShroudData shroud = Shrouds[shroudIndex];
		absorption += GetSmokeAbsorption(shroud, cameraPosition, rayDirection, rayLength, noise);
		eyeGlow += GetEyeGlow(shroudIndex, cameraPosition, rayDirection, rayLength, noise);

		float strength = ShroudStrength * shroud.StrengthScale;
		float cast = shroud.AirDarkness * ShroudAirDensity * Haze * strength * DarkLight::RayDensity(shroud.Center - cameraPosition, ShroudReach * shroud.ReachScale, rayDirection, rayLength);

		float3 fromCenter = worldPosition - shroud.Center;
		[branch] if (!isSky && dot(fromCenter, fromCenter) < shroud.BoundRadius * shroud.BoundRadius)
		{
			float3 outward;
			float bodyDistance = max(GetBodyDistance(worldPosition, shroud, outward), 0.0);
			float surface = strength * DarkLight::Falloff(bodyDistance, ShroudReach * shroud.ReachScale) * lerp(1.0, saturate(dot(normal, -outward)), Directional);
			[branch] if (ShadowSteps > 0 && surface > MinAbsorption)
				surface *= GetScreenSpaceVisibility(position, position - outward * bodyDistance, ShroudCoreRadius, noise, eye);
			cast += surface;
		}
		cast *= cast;
		overlap += cast * cast;
	}

	// Overlapping creatures darken little more than the strongest one, or a group would black out everything.
	absorption += sqrt(sqrt(overlap));

	if (eyeGlow < MinAbsorption && all(absorption < MinAbsorption))
		return;

	float4 color = SceneColor[pixel];
	color.rgb *= exp(-absorption * AbsorptionScale);
	color.rgb += pow(max(EyeColor * eyeGlow, 0.0), AbsorptionScale);
	SceneColor[pixel] = color;
}
