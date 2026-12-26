// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#include "Exposure.h"

#include "Renderer.h"

#include "shaders/MeterCS.h"

#include <detours/detours.h>

namespace DarkLight::Exposure
{
	namespace
	{
		constexpr UINT kGroupSize = 8;
		constexpr UINT kHistogramBins = 256;
		constexpr UINT kSizeDivisor = 2;  // The metering looks at one pixel in 64, so half the size is plenty

		using Dispatch = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT);
		Dispatch dispatch = nullptr;

		struct Target
		{
			ComPtr<ID3D11Texture2D>           texture;
			ComPtr<ID3D11ShaderResourceView>  srv;
			ComPtr<ID3D11UnorderedAccessView> uav;
			UINT                              width = 0;
			UINT                              height = 0;

			bool Resize(UINT a_width, UINT a_height, DXGI_FORMAT a_format)
			{
				if (texture && width == a_width && height == a_height)
					return true;
				*this = {};
				auto*                      device = Renderer::GetDevice();
				const D3D11_TEXTURE2D_DESC desc{ a_width, a_height, 1, 1, a_format, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0 };
				if (!device || FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())) || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, srv.GetAddressOf())) ||
					FAILED(device->CreateUnorderedAccessView(texture.Get(), nullptr, uav.GetAddressOf()))) {
					*this = {};
					return false;
				}
				width = a_width;
				height = a_height;
				return true;
			}
		};

		// Only the thread that renders touches these.
		Target                      darkness;
		Target                      metered;
		ComPtr<ID3D11ComputeShader> shader;
		ComPtr<ID3D11Buffer>        constants;
		std::array<float, 4>        used{};
		bool                        drawn = false;

		bool IsStructured(ID3D11UnorderedAccessView* a_view, UINT a_count)
		{
			if (!a_view)
				return false;
			ComPtr<ID3D11Resource> resource;
			ComPtr<ID3D11Buffer>   buffer;
			a_view->GetResource(resource.GetAddressOf());
			if (FAILED(resource.As(&buffer)))
				return false;
			D3D11_BUFFER_DESC desc{};
			buffer->GetDesc(&desc);
			return desc.StructureByteStride == sizeof(std::uint32_t) && desc.ByteWidth == a_count * sizeof(std::uint32_t);
		}

		/** @brief The picture, when the pass about to run is the metering one: it writes a histogram and the adapted brightness. */
		ComPtr<ID3D11Texture2D> GetMeteredScene(ID3D11DeviceContext* a_context, ComPtr<ID3D11ShaderResourceView>& a_view)
		{
			std::array<ID3D11UnorderedAccessView*, 2> outputs{};
			a_context->CSGetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data());
			const bool metering = IsStructured(outputs[0], kHistogramBins) && IsStructured(outputs[1], 1);
			for (auto* output : outputs) {
				if (output)
					output->Release();
			}
			if (!metering)
				return {};
			ComPtr<ID3D11Resource>  resource;
			ComPtr<ID3D11Texture2D> texture;
			a_context->CSGetShaderResources(0, 1, a_view.ReleaseAndGetAddressOf());
			if (a_view)
				a_view->GetResource(resource.GetAddressOf());
			if (!resource || FAILED(resource.As(&texture)))
				return {};
			return texture;
		}

		bool CreateResources(const D3D11_TEXTURE2D_DESC& a_scene)
		{
			auto* device = Renderer::GetDevice();
			if (!device)
				return false;
			if (!shader && FAILED(device->CreateComputeShader(g_MeterCS, sizeof(g_MeterCS), nullptr, shader.GetAddressOf())))
				return false;
			const D3D11_BUFFER_DESC desc{ .ByteWidth = sizeof(used), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER };
			if (!constants && FAILED(device->CreateBuffer(&desc, nullptr, constants.GetAddressOf())))
				return false;
			return metered.Resize(std::max(a_scene.Width / kSizeDivisor, 1u), std::max(a_scene.Height / kSizeDivisor, 1u), DXGI_FORMAT_R16G16B16A16_FLOAT);
		}

		/** @brief Fills `metered`. The pass's own state is put back, except for t0. */
		void RemoveDarkness(ID3D11DeviceContext* a_context, ID3D11ShaderResourceView* a_scene)
		{
			ComPtr<ID3D11ComputeShader>                oldShader;
			std::array<ID3D11ClassInstance*, 256>      instances{};
			UINT                                       instanceCount = static_cast<UINT>(instances.size());
			ComPtr<ID3D11Buffer>                       oldConstants;
			ComPtr<ID3D11ShaderResourceView>           oldView;
			ComPtr<ID3D11UnorderedAccessView>          oldOutput;
			a_context->CSGetShader(oldShader.GetAddressOf(), instances.data(), &instanceCount);
			a_context->CSGetConstantBuffers(0, 1, oldConstants.GetAddressOf());
			a_context->CSGetShaderResources(1, 1, oldView.GetAddressOf());
			a_context->CSGetUnorderedAccessViews(0, 1, oldOutput.GetAddressOf());

			a_context->UpdateSubresource(constants.Get(), 0, nullptr, used.data(), 0, 0);
			const std::array<ID3D11ShaderResourceView*, 2> views{ a_scene, darkness.srv.Get() };
			a_context->CSSetShader(shader.Get(), nullptr, 0);
			a_context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
			a_context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
			a_context->CSSetUnorderedAccessViews(0, 1, metered.uav.GetAddressOf(), nullptr);
			dispatch(a_context, (metered.width + kGroupSize - 1) / kGroupSize, (metered.height + kGroupSize - 1) / kGroupSize, 1);

			constexpr UINT kKeepCounter = static_cast<UINT>(-1);
			a_context->CSSetUnorderedAccessViews(0, 1, oldOutput.GetAddressOf(), &kKeepCounter);
			a_context->CSSetShaderResources(1, 1, oldView.GetAddressOf());
			a_context->CSSetConstantBuffers(0, 1, oldConstants.GetAddressOf());
			a_context->CSSetShader(oldShader.Get(), instances.data(), instanceCount);
			for (UINT i = 0; i < instanceCount; ++i)
				instances[i]->Release();
		}

		void STDMETHODCALLTYPE OnDispatch(ID3D11DeviceContext* a_context, UINT a_x, UINT a_y, UINT a_z)
		{
			// Other threads have contexts of their own, and they never see `drawn` before this check.
			if (a_context != Renderer::GetContext() || !drawn) {
				dispatch(a_context, a_x, a_y, a_z);
				return;
			}
			ComPtr<ID3D11ShaderResourceView> view;
			const auto                       scene = GetMeteredScene(a_context, view);
			D3D11_TEXTURE2D_DESC             desc{};
			if (scene)
				scene->GetDesc(&desc);
			if (!scene || desc.SampleDesc.Count != 1 || !CreateResources(desc)) {
				dispatch(a_context, a_x, a_y, a_z);
				return;
			}
			drawn = false;
			static std::once_flag logged;
			std::call_once(logged, [&] { logger::info("Auto exposure found ({}x{}): it now measures the picture without the darkness", desc.Width, desc.Height); });
			RemoveDarkness(a_context, view.Get());
			a_context->CSSetShaderResources(0, 1, metered.srv.GetAddressOf());
			dispatch(a_context, a_x, a_y, a_z);
			a_context->CSSetShaderResources(0, 1, view.GetAddressOf());
		}
	}

	void Install()
	{
		constexpr std::size_t kDispatchIndex = 41;
		auto*                 context = Renderer::GetContext();
		if (!context)
			return;
		dispatch = reinterpret_cast<Dispatch>((*reinterpret_cast<void***>(context))[kDispatchIndex]);
		DetourTransactionBegin();
		DetourUpdateThread(GetCurrentThread());
		DetourAttach(reinterpret_cast<void**>(&dispatch), reinterpret_cast<void*>(OnDispatch));
		if (const auto result = DetourTransactionCommit(); result != NO_ERROR) {
			dispatch = nullptr;
			logger::warn("Compute passes cannot be watched ({}); auto exposure may brighten the darkness", result);
		}
	}

	ID3D11UnorderedAccessView* GetDarkness(const D3D11_TEXTURE2D_DESC& a_scene)
	{
		return dispatch && darkness.Resize(a_scene.Width, a_scene.Height, DXGI_FORMAT_R16_FLOAT) ? darkness.uav.Get() : nullptr;
	}

	void SetDrawn(float a_usedWidth, float a_usedHeight)
	{
		used = { a_usedWidth, a_usedHeight, 0.0f, 0.0f };
		drawn = true;
	}

	void Clear()
	{
		drawn = false;
	}
}
