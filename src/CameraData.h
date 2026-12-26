// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#pragma once

#include <DirectXMath.h>

#include <array>
#include <cstddef>

// The per-frame constants shaders/Frame.hlsli reads, filled from a camera. No game types, so that the offline tests can use it.
namespace DarkLight
{
	inline constexpr std::size_t kMaxEyes = 2;
	inline constexpr std::size_t kCameraRows = 42 * kMaxEyes + 3;

	struct CameraConstants
	{
		std::array<DirectX::XMFLOAT4, kCameraRows> rows{};
	};

	/** @brief One eye. The matrices are the game's, for row vectors; the shader reads them transposed. Only what the shader uses is filled. */
	inline void SetEye(CameraConstants& a_constants, std::size_t a_eyes, std::size_t a_eye, DirectX::FXMMATRIX a_view, DirectX::CXMMATRIX a_projection, DirectX::CXMMATRIX a_viewProjection,
		const DirectX::XMFLOAT3& a_position)
	{
		using namespace DirectX;
		const auto set = [&](std::size_t a_place, FXMMATRIX a_matrix) {
			const XMMATRIX transposed = XMMatrixTranspose(a_matrix);
			for (std::size_t row = 0; row < 4; ++row)
				XMStoreFloat4(&a_constants.rows[(a_place * a_eyes + a_eye) * 4 + row], transposed.r[row]);
		};
		set(0, a_view);
		set(1, a_projection);
		set(2, a_viewProjection);
		set(7, XMMatrixInverse(nullptr, a_view));
		set(8, XMMatrixInverse(nullptr, a_viewProjection));
		a_constants.rows[40 * a_eyes + a_eye] = { a_position.x, a_position.y, a_position.z, 0.0f };
	}

	/** @brief Share of the screen buffers in use. */
	inline void SetUsedShare(CameraConstants& a_constants, std::size_t a_eyes, float a_width, float a_height)
	{
		a_constants.rows[42 * a_eyes + 1] = { a_width, a_height, a_width, a_height };
		a_constants.rows[42 * a_eyes + 2] = { 1.0f / a_width, 1.0f / a_height, a_width, a_width };
	}
}
