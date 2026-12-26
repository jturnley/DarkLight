// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#include "Probe.h"

#include <DirectXPackedVector.h>

namespace DarkLight::Probe
{
	namespace
	{
		constexpr auto        kInterval = std::chrono::seconds(4);
		constexpr std::size_t kPoints = 5;

		struct Image
		{
			std::vector<std::array<float, 3>> pixels;
			std::uint32_t                     width = 0;
			std::uint32_t                     height = 0;
		};

		Image         before;
		std::uint32_t usedWidth = 0;
		std::uint32_t usedHeight = 0;

		std::array<std::pair<std::uint32_t, std::uint32_t>, kPoints> GetPoints()
		{
			const auto at = [](float a_x, float a_y) { return std::pair{ static_cast<std::uint32_t>(usedWidth * a_x), static_cast<std::uint32_t>(usedHeight * a_y) }; };
			return { at(0.5f, 0.5f), at(0.25f, 0.3f), at(0.75f, 0.3f), at(0.25f, 0.8f), at(0.02f, 0.02f) };
		}

		// Calls a_read(data, row pitch) with the texture's first level.
		bool Read(ID3D11DeviceContext* a_context, ID3D11Texture2D* a_texture, auto&& a_read)
		{
			ComPtr<ID3D11Device> device;
			a_context->GetDevice(device.GetAddressOf());
			D3D11_TEXTURE2D_DESC desc{};
			a_texture->GetDesc(&desc);
			desc.Usage = D3D11_USAGE_STAGING;
			desc.BindFlags = 0;
			desc.MiscFlags = 0;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			ComPtr<ID3D11Texture2D>  copy;
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(device->CreateTexture2D(&desc, nullptr, copy.GetAddressOf()))) {
				logger::warn("  a texture of format {} cannot be read back", static_cast<int>(desc.Format));
				return false;
			}
			a_context->CopyResource(copy.Get(), a_texture);
			if (FAILED(a_context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				return false;
			a_read(static_cast<const std::byte*>(mapped.pData), mapped.RowPitch, desc);
			a_context->Unmap(copy.Get(), 0);
			return true;
		}

		Image ReadScene(ID3D11DeviceContext* a_context, ID3D11Texture2D* a_scene)
		{
			using namespace DirectX;
			Image image;
			Read(a_context, a_scene, [&](const std::byte* a_data, std::uint32_t a_pitch, const D3D11_TEXTURE2D_DESC& a_desc) {
				const bool halves = a_desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT || a_desc.Format == DXGI_FORMAT_R16G16B16A16_TYPELESS;
				if (!halves && a_desc.Format != DXGI_FORMAT_R11G11B10_FLOAT) {
					logger::warn("  the scene has format {}, which this report cannot read", static_cast<int>(a_desc.Format));
					return;
				}
				image.width = std::min(usedWidth, a_desc.Width);
				image.height = std::min(usedHeight, a_desc.Height);
				image.pixels.reserve(static_cast<std::size_t>(image.width) * image.height);
				for (std::uint32_t y = 0; y < image.height; ++y) {
					const auto* row = a_data + static_cast<std::size_t>(y) * a_pitch;
					for (std::uint32_t x = 0; x < image.width; ++x) {
						XMFLOAT4 color;
						XMStoreFloat4(&color, halves ? PackedVector::XMLoadHalf4(reinterpret_cast<const PackedVector::XMHALF4*>(row) + x) :
						                               PackedVector::XMLoadFloat3PK(reinterpret_cast<const PackedVector::XMFLOAT3PK*>(row) + x));
						image.pixels.push_back({ color.x, color.y, color.z });
					}
				}
			});
			return image;
		}

		void LogImage(const char* a_name, const Image& a_image)
		{
			if (a_image.pixels.empty())
				return;
			std::string text;
			for (const auto& [x, y] : GetPoints()) {
				if (x < a_image.width && y < a_image.height) {
					const auto& color = a_image.pixels[static_cast<std::size_t>(y) * a_image.width + x];
					text += std::format(" ({:.4f} {:.4f} {:.4f})", color[0], color[1], color[2]);
				}
			}
			std::size_t changed = 0;
			if (&a_image != &before && a_image.pixels.size() == before.pixels.size()) {
				for (std::size_t i = 0; i < a_image.pixels.size(); ++i)
					changed += a_image.pixels[i] != before.pixels[i];
				text += std::format("; {:.2f}% of the pixels differ from before", 100.0 * static_cast<double>(changed) / static_cast<double>(a_image.pixels.size()));
			}
			logger::info("  scene {}:{}", a_name, text);
		}

		void LogCamera(const char* a_name, ID3D11DeviceContext* a_context, ID3D11Buffer* a_buffer)
		{
			ComPtr<ID3D11Device> device;
			a_context->GetDevice(device.GetAddressOf());
			D3D11_BUFFER_DESC desc{};
			a_buffer->GetDesc(&desc);
			desc.Usage = D3D11_USAGE_STAGING;
			desc.BindFlags = 0;
			desc.MiscFlags = 0;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			ComPtr<ID3D11Buffer>     copy;
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(device->CreateBuffer(&desc, nullptr, copy.GetAddressOf())))
				return;
			a_context->CopyResource(copy.Get(), a_buffer);
			if (FAILED(a_context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				return;
			const auto* rows = static_cast<const std::array<float, 4>*>(mapped.pData);
			const auto  log = [&](const char* a_name, std::size_t a_row, std::size_t a_count) {
                std::string text;
                for (std::size_t i = a_row; i < a_row + a_count && (i + 1) * 16 <= desc.ByteWidth; ++i)
                    text += std::format(" [{:.6g} {:.6g} {:.6g} {:.6g}]", rows[i][0], rows[i][1], rows[i][2], rows[i][3]);
                logger::info("  {}{}", a_name, text);
			};
			logger::info("  {}: {} bytes", a_name, desc.ByteWidth);
			if (!REL::Module::IsVR()) {
				log("projection", 4, 4);
				log("inverse view", 28, 4);
				log("inverse view projection", 32, 4);
				log("camera, resolution", 40, 5);
			}
			a_context->Unmap(copy.Get(), 0);
		}

		void LogDepth(ID3D11DeviceContext* a_context, ID3D11ShaderResourceView* a_view)
		{
			ComPtr<ID3D11Resource>  resource;
			ComPtr<ID3D11Texture2D> texture;
			a_view->GetResource(resource.GetAddressOf());
			if (FAILED(resource.As(&texture)))
				return;
			Read(a_context, texture.Get(), [&](const std::byte* a_data, std::uint32_t a_pitch, const D3D11_TEXTURE2D_DESC& a_desc) {
				const bool  wide = a_desc.Format == DXGI_FORMAT_R32G8X24_TYPELESS;
				const bool  packed = a_desc.Format == DXGI_FORMAT_R24G8_TYPELESS;
				std::string text;
				for (const auto& [x, y] : GetPoints()) {
					if (x >= a_desc.Width || y >= a_desc.Height)
						continue;
					std::uint32_t bits = 0;
					std::memcpy(&bits, a_data + static_cast<std::size_t>(y) * a_pitch + static_cast<std::size_t>(x) * (wide ? 8 : 4), sizeof(bits));
					text += std::format(" {:.7f}", packed ? static_cast<float>(bits & 0xFFFFFF) / 16777215.0f : std::bit_cast<float>(bits));
				}
				logger::info("  depth {}x{} format {}:{}", a_desc.Width, a_desc.Height, static_cast<int>(a_desc.Format), text);
			});
		}
	}

	bool IsDue()
	{
		static std::chrono::steady_clock::time_point last;
		const auto                                   now = std::chrono::steady_clock::now();
		if (now - last < kInterval)
			return false;
		last = now;
		return true;
	}

	void BeforeDraw(const Inputs& a_inputs, const FrameData& a_frame, std::uint32_t a_width, std::uint32_t a_height)
	{
		usedWidth = a_width;
		usedHeight = a_height;
		D3D11_TEXTURE2D_DESC desc{};
		a_inputs.scene->GetDesc(&desc);
		ComPtr<ID3D11Resource> written;
		a_inputs.output->GetResource(written.GetAddressOf());
		logger::info("Draw: {} lights, {} bodies, normals {}, scale {:.3f}; scene {}x{} format {}, drawn {}x{}, the target is {}", a_frame.lightCount, a_frame.bodyCount,
			a_frame.hasNormals, a_frame.absorptionScale, desc.Width, desc.Height, static_cast<int>(desc.Format), a_width, a_height,
			written.Get() == static_cast<ID3D11Resource*>(a_inputs.scene) ? "the scene" : "ANOTHER TEXTURE");
		if (a_frame.lightCount > 0) {
			const auto& light = a_frame.lights[0];
			logger::info("  light 0 at {:.0f} {:.0f} {:.0f}, radius {:.0f}, absorption {:.2f} {:.2f} {:.2f}", light.position.x, light.position.y, light.position.z, light.radius,
				light.absorption.x, light.absorption.y, light.absorption.z);
		}
		if (a_frame.bodyCount > 0) {
			const auto& body = a_frame.bodies[0];
			logger::info("  body 0 at {:.0f} {:.0f} {:.0f}, {} parts, reach {:.0f}, strength {:.2f}, air {:.2f}, smoke {:.0f} x {:.3f}", body.center.x, body.center.y, body.center.z,
				body.capsuleCount, body.reach, body.strength, body.air, body.smokeReach, body.smokeDensity);
		}
		LogCamera("camera used", a_inputs.context, a_inputs.camera);
		LogCamera("camera left by the game", a_inputs.context, a_inputs.gameConstants);
		LogDepth(a_inputs.context, a_inputs.depth);
		before = ReadScene(a_inputs.context, a_inputs.scene);
		LogImage("before", before);
	}

	void AfterDraw(const Inputs& a_inputs)
	{
		LogImage("after", ReadScene(a_inputs.context, a_inputs.scene));
	}
}
