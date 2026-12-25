// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#include "Renderer.h"

#include "Bridge.h"

#include "shaders/DarkLightCS.h"
#include "shaders/DarkLightCS_VR.h"

namespace DarkLight::Renderer
{
	namespace
	{
		constexpr UINT kGroupSize = 8;
		constexpr UINT kGameConstantsSlot = 12;

		ComPtr<ID3D11ComputeShader> shader;
		ComPtr<ID3D11Buffer>        constants;
		bool                        failed = false;

		template <class T, class U>
		T* AsReal(U* a_pointer)
		{
			return reinterpret_cast<T*>(a_pointer);
		}

		bool CreateResources()
		{
			if (shader && constants)
				return true;
			auto* device = GetDevice();
			if (failed || !device)
				return false;
			const bool vr = REL::Module::IsVR();
			const auto created = vr ? device->CreateComputeShader(g_DarkLightCS_VR, sizeof(g_DarkLightCS_VR), nullptr, shader.ReleaseAndGetAddressOf()) :
			                          device->CreateComputeShader(g_DarkLightCS, sizeof(g_DarkLightCS), nullptr, shader.ReleaseAndGetAddressOf());
			const D3D11_BUFFER_DESC desc{ .ByteWidth = sizeof(FrameData), .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE };
			failed = FAILED(created) || FAILED(device->CreateBuffer(&desc, nullptr, constants.ReleaseAndGetAddressOf()));
			if (failed)
				logger::error("Could not create the darkness shader; nothing is drawn");
			return !failed;
		}

		// The compute state this pass changes, put back when it ends.
		class ComputeStateGuard
		{
		public:
			explicit ComputeStateGuard(ID3D11DeviceContext* a_context) :
				context(a_context)
			{
				context->CSGetShader(&oldShader, instances.data(), &instanceCount);
				context->CSGetConstantBuffers(0, 1, &frameBuffer);
				context->CSGetConstantBuffers(kGameConstantsSlot, 1, &gameBuffer);
				context->CSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
				context->CSGetUnorderedAccessViews(0, 1, &output);
				context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth);
			}

			~ComputeStateGuard()
			{
				// The target must leave the compute stage before it can be drawn to again.
				ID3D11UnorderedAccessView*               noOutput = nullptr;
				std::array<ID3D11ShaderResourceView*, 2> noViews{};
				context->CSSetUnorderedAccessViews(0, 1, &noOutput, nullptr);
				context->CSSetShaderResources(0, static_cast<UINT>(noViews.size()), noViews.data());
				context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth);
				context->CSSetShader(oldShader, instances.data(), instanceCount);
				context->CSSetConstantBuffers(0, 1, &frameBuffer);
				context->CSSetConstantBuffers(kGameConstantsSlot, 1, &gameBuffer);
				context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
				constexpr UINT kKeepCounter = static_cast<UINT>(-1);
				context->CSSetUnorderedAccessViews(0, 1, &output, &kKeepCounter);
				const auto release = [](IUnknown* a_object) {
					if (a_object)
						a_object->Release();
				};
				release(oldShader);
				std::ranges::for_each(instances | std::views::take(instanceCount), release);
				release(frameBuffer);
				release(gameBuffer);
				std::ranges::for_each(views, release);
				release(output);
				std::ranges::for_each(targets, release);
				release(depth);
			}

			ComputeStateGuard(const ComputeStateGuard&) = delete;
			ComputeStateGuard& operator=(const ComputeStateGuard&) = delete;

		private:
			ID3D11DeviceContext*                                                        context;
			ID3D11ComputeShader*                                                        oldShader = nullptr;
			std::array<ID3D11ClassInstance*, 256>                                       instances{};
			UINT                                                                        instanceCount = 256;
			ID3D11Buffer*                                                               frameBuffer = nullptr;
			ID3D11Buffer*                                                               gameBuffer = nullptr;
			std::array<ID3D11ShaderResourceView*, 2>                                    views{};
			ID3D11UnorderedAccessView*                                                  output = nullptr;
			std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets{};
			ID3D11DepthStencilView*                                                     depth = nullptr;
		};

		bool HasNormalGloss(ID3D11ShaderResourceView* a_view)
		{
			if (!a_view)
				return false;
			D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
			a_view->GetDesc(&desc);
			return desc.Format == DXGI_FORMAT_R10G10B10A2_UNORM && desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D;
		}

		// Every texel is drawn at the scale dynamic resolution and upscalers give the world.
		float GetUsedShare(float a_ratio)
		{
			return std::isfinite(a_ratio) && a_ratio > 0.0f ? std::min(a_ratio, 1.0f) : 1.0f;
		}

		void LogOnce(const char* a_problem)
		{
			static std::unordered_set<std::string> logged;
			if (logged.insert(a_problem).second)
				logger::error("{}; the darkness is not drawn", a_problem);
		}

		struct Targets
		{
			ID3D11UnorderedAccessView* output;
			ID3D11Texture2D*           texture;
			ID3D11ShaderResourceView*  depth;
			ID3D11ShaderResourceView*  normalGloss;
			ID3D11Buffer*              gameConstants;
		};

		std::optional<Targets> GetTargets()
		{
			auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
			if (!renderer)
				return std::nullopt;
			static const REL::Relocation<ID3D11Buffer**> gameConstants{ REL::RelocationID(524768, 411384) };
			auto&                                        renderTargets = renderer->GetRuntimeData().renderTargets;
			auto&                                        main = renderTargets[RE::RENDER_TARGETS::kMAIN];
			const Targets                                targets{
				AsReal<ID3D11UnorderedAccessView>(main.UAV),
				AsReal<ID3D11Texture2D>(main.texture),
				AsReal<ID3D11ShaderResourceView>(renderer->GetDepthStencilData().depthStencils[RE::RENDER_TARGETS_DEPTHSTENCIL::kPOST_ZPREPASS_COPY].depthSRV),
				AsReal<ID3D11ShaderResourceView>(renderTargets[kNormalGloss].SRV),
				*gameConstants
			};
			if (!targets.output || !targets.texture) {
				LogOnce("The game's main target cannot be written by a compute shader (Community Shaders or one of its forks is needed)");
				return std::nullopt;
			}
			if (!targets.depth || !targets.gameConstants) {
				LogOnce("The game's depth or camera constants are missing");
				return std::nullopt;
			}
			return targets;
		}
	}

	ID3D11Device* GetDevice()
	{
		auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
		return data ? AsReal<ID3D11Device>(data->forwarder) : nullptr;
	}

	ID3D11DeviceContext* GetContext()
	{
		auto* data = RE::BSGraphics::Renderer::GetRendererDataSingleton();
		return data ? AsReal<ID3D11DeviceContext>(data->context) : nullptr;
	}

	bool IsReady()
	{
		return CreateResources() && GetTargets().has_value();
	}

	bool Draw(FrameData& a_frame)
	{
		auto*      context = GetContext();
		auto*      state = RE::BSGraphics::State::GetSingleton();
		const auto targets = GetTargets();
		if (!context || !state || !targets || !CreateResources())
			return false;
		auto* const output = targets->output;
		auto* const texture = targets->texture;
		auto* const depth = targets->depth;
		auto* const normalGloss = targets->normalGloss;

		D3D11_TEXTURE2D_DESC size{};
		texture->GetDesc(&size);
		a_frame.bufferSize[0] = static_cast<float>(size.Width);
		a_frame.bufferSize[1] = static_cast<float>(size.Height);
		a_frame.hasNormals = HasNormalGloss(normalGloss) && Bridge::IsSuiteDrawing();

		D3D11_MAPPED_SUBRESOURCE mapped{};
		if (FAILED(context->Map(constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
			return false;
		std::memcpy(mapped.pData, &a_frame, sizeof(a_frame));
		context->Unmap(constants.Get(), 0);

		const ComputeStateGuard guard(context);
		context->OMSetRenderTargets(0, nullptr, nullptr);
		ID3D11Buffer*                                  frameBuffer = constants.Get();
		ID3D11Buffer*                                  gameBuffer = targets->gameConstants;
		const std::array<ID3D11ShaderResourceView*, 2> views{ depth, a_frame.hasNormals ? normalGloss : nullptr };
		context->CSSetConstantBuffers(0, 1, &frameBuffer);
		context->CSSetConstantBuffers(kGameConstantsSlot, 1, &gameBuffer);
		context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
		context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
		context->CSSetShader(shader.Get(), nullptr, 0);

		const auto& runtime = state->GetRuntimeData();
		const auto  width = static_cast<UINT>(std::ceil(a_frame.bufferSize[0] * GetUsedShare(runtime.dynamicResolutionWidthRatio)));
		const auto  height = static_cast<UINT>(std::ceil(a_frame.bufferSize[1] * GetUsedShare(runtime.dynamicResolutionHeightRatio)));
		context->Dispatch((width + kGroupSize - 1) / kGroupSize, (height + kGroupSize - 1) / kGroupSize, 1);
		return true;
	}
}
