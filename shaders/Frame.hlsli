// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.
// Adapted from the Dark Light feature written for Open Shaders.
// The game's own per-frame constants (b12). They have the same layout in every game version but VR, which holds two eyes.
#ifndef FRAME_HLSLI
#define FRAME_HLSLI

#if defined(VR)
#	define EYES 2
#else
#	define EYES 1
#endif

cbuffer PerFrame : register(b12)
{
	row_major float4x4 CameraView[EYES];
	row_major float4x4 CameraProj[EYES];
	row_major float4x4 CameraViewProj[EYES];
	row_major float4x4 CameraViewProjUnjittered[EYES];
	row_major float4x4 CameraPreviousViewProjUnjittered[EYES];
	row_major float4x4 CameraProjUnjittered[EYES];
	row_major float4x4 CameraProjUnjitteredInverse[EYES];
	row_major float4x4 CameraViewInverse[EYES];
	row_major float4x4 CameraViewProjInverse[EYES];
	row_major float4x4 CameraProjInverse[EYES];
	float4 CameraPosAdjust[EYES];
	float4 CameraPreviousPosAdjust[EYES];
	float4 FrameParams;
	float4 DynamicResolutionParams1;  // Scale of the used part of the screen buffers
	float4 DynamicResolutionParams2;  // Its inverse
};

namespace Frame
{
	uint GetEye(float2 uv)
	{
#if defined(VR)
		return uv.x >= 0.5 ? 1 : 0;
#else
		return 0;
#endif
	}

	/** @brief From the screen both eyes share to the eye's own. */
	float2 ToEyeUV(float2 uv, uint eye)
	{
#if defined(VR)
		uv.x = 2.0 * uv.x - float(eye);
#endif
		return uv;
	}

	float2 FromEyeUV(float2 uv, uint eye)
	{
#if defined(VR)
		uv.x = (saturate(uv.x) + float(eye)) * 0.5;
#endif
		return uv;
	}

	/** @brief Some shader suites draw the world with depth reversed: 1 at the near plane and 0 at the far one. */
	bool IsReverseDepth(uint eye)
	{
		return CameraProj[eye][2][2] * CameraProj[eye][3][2] < 0.0;
	}

	float FarPlaneDepth(uint eye)
	{
		return IsReverseDepth(eye) ? 0.0 : 1.0;
	}

	/** @brief Distance along the view direction, whichever way depth runs. */
	float ToViewDepth(float depth, uint eye)
	{
		float divisor = depth * CameraProj[eye][3][2] - CameraProj[eye][2][2];
		return CameraProj[eye][2][3] / (abs(divisor) < 1e-9 ? (divisor < 0.0 ? -1e-9 : 1e-9) : divisor);
	}

	float NearPlaneDistance(uint eye)
	{
		return ToViewDepth(1.0 - FarPlaneDepth(eye), eye);
	}

	float3 WorldToView(float3 position, uint eye)
	{
		return mul(CameraView[eye], float4(position, 1.0)).xyz;
	}

	float2 ViewToUV(float3 position, uint eye)
	{
		float4 clip = mul(CameraProj[eye], float4(position, 1.0));
		return clip.xy / clip.w * float2(0.5, -0.5) + 0.5;
	}

	/** @brief Camera-relative position of a pixel. */
	float3 Unproject(float2 uv, float depth, uint eye)
	{
		float4 position = mul(CameraViewProjInverse[eye], float4(2.0 * float2(uv.x, 1.0 - uv.y) - 1.0, depth, 1.0));
		return position.xyz / position.w;
	}
}

#endif  // FRAME_HLSLI
