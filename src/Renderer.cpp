// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#include "Renderer.h"

#include "Bridge.h"
#include "CameraData.h"
#include "Exposure.h"
#include "Probe.h"

#include "shaders/DarkLightCS.h"
#include "shaders/DarkLightCS_VR.h"
#include "shaders/HandsCS.h"

namespace DarkLight::Renderer
{
	namespace
	{
		constexpr UINT kGroupSize = 8;
		constexpr UINT kGameConstantsSlot = 12;

		ComPtr<ID3D11ComputeShader> shader;
		ComPtr<ID3D11Buffer>        constants;
		ComPtr<ID3D11Buffer>        cameraConstants;
		ComPtr<ID3D11ComputeShader> handsShader;
		ComPtr<ID3D11Buffer>        handsConstants;
		bool                        failed = false;

		template <class T, class U>
		T* AsReal(U* a_pointer)
		{
			return reinterpret_cast<T*>(a_pointer);
		}

		bool CreateResources()
		{
			if (shader && constants && cameraConstants)
				return true;
			auto* device = GetDevice();
			if (failed || !device)
				return false;
			const bool vr = REL::Module::IsVR();
			const auto created = vr ? device->CreateComputeShader(g_DarkLightCS_VR, sizeof(g_DarkLightCS_VR), nullptr, shader.ReleaseAndGetAddressOf()) :
			                          device->CreateComputeShader(g_DarkLightCS, sizeof(g_DarkLightCS), nullptr, shader.ReleaseAndGetAddressOf());
			const auto createConstants = [&](std::size_t a_size, ComPtr<ID3D11Buffer>& a_buffer) {
				const D3D11_BUFFER_DESC desc{ .ByteWidth = static_cast<UINT>(a_size), .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE };
				return SUCCEEDED(device->CreateBuffer(&desc, nullptr, a_buffer.ReleaseAndGetAddressOf()));
			};
			failed = FAILED(created) || !createConstants(sizeof(FrameData), constants) || !createConstants(sizeof(CameraConstants), cameraConstants);
			// The hands can do without: a failure here must not turn off the rest.
			if (!failed && !vr && (FAILED(device->CreateComputeShader(g_HandsCS, sizeof(g_HandsCS), nullptr, handsShader.ReleaseAndGetAddressOf())) || !createConstants(sizeof(Float4), handsConstants))) {
				handsShader.Reset();
				logger::warn("The night cannot reach the player's hands");
			}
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
				context->CSGetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data());
				context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth);
			}

			~ComputeStateGuard()
			{
				// The target must leave the compute stage before it can be drawn to again.
				std::array<ID3D11UnorderedAccessView*, 2> noOutputs{};
				std::array<ID3D11ShaderResourceView*, 2> noViews{};
				context->CSSetUnorderedAccessViews(0, static_cast<UINT>(noOutputs.size()), noOutputs.data(), nullptr);
				context->CSSetShaderResources(0, static_cast<UINT>(noViews.size()), noViews.data());
				context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth);
				context->CSSetShader(oldShader, instances.data(), instanceCount);
				context->CSSetConstantBuffers(0, 1, &frameBuffer);
				context->CSSetConstantBuffers(kGameConstantsSlot, 1, &gameBuffer);
				context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
				constexpr std::array<UINT, 2> kKeepCounters{ static_cast<UINT>(-1), static_cast<UINT>(-1) };
				context->CSSetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data(), kKeepCounters.data());
				const auto release = [](IUnknown* a_object) {
					if (a_object)
						a_object->Release();
				};
				release(oldShader);
				std::ranges::for_each(instances | std::views::take(instanceCount), release);
				release(frameBuffer);
				release(gameBuffer);
				std::ranges::for_each(views, release);
				std::ranges::for_each(outputs, release);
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
			std::array<ID3D11UnorderedAccessView*, 2>                                   outputs{};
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

		bool Upload(ID3D11DeviceContext* a_context, ID3D11Buffer* a_buffer, const auto& a_data)
		{
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(a_context->Map(a_buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
				return false;
			std::memcpy(mapped.pData, &a_data, sizeof(a_data));
			a_context->Unmap(a_buffer, 0);
			return true;
		}

		/**
		 * @brief The world's camera from the game's own table.
		 *
		 * The constants the game leaves bound after the world cannot be used: in interiors the last pass has already put another camera into them.
		 */
		bool GetCamera(RE::BSGraphics::State& a_state, float a_usedWidth, float a_usedHeight, CameraConstants& a_constants)
		{
			const auto* camera = RE::Main::WorldRootCamera();
			auto*       entry = camera ? a_state.FindCameraDataCache(camera, true) : nullptr;
			if (camera && !entry)
				entry = a_state.FindCameraDataCache(camera, false);
			if (!entry)
				return false;
			const std::uint32_t eyes = REL::Module::IsVR() ? 2 : 1;
			for (std::uint32_t eye = 0; eye < eyes; ++eye) {
				const auto* view = entry->GetViewData(eye);
				const auto* position = entry->GetPosAdjust(eye);
				if (!view || !position)
					return false;
				SetEye(a_constants, eyes, eye, view->viewMat, view->projMat, view->viewProjMat, { position->x, position->y, position->z });
			}
			SetUsedShare(a_constants, eyes, a_usedWidth, a_usedHeight);
			return true;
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

	void DrawHands(const FrameData& a_frame)
	{
		auto*      context = GetContext();
		auto*      renderer = RE::BSGraphics::Renderer::GetSingleton();
		auto*      state = RE::BSGraphics::State::GetSingleton();
		const auto targets = GetTargets();
		if (!context || !renderer || !state || !targets || !handsShader || !handsConstants)
			return;
		auto* const depth = AsReal<ID3D11ShaderResourceView>(renderer->GetDepthStencilData().depthStencils[RE::RENDER_TARGETS_DEPTHSTENCIL::kMAIN].depthSRV);
		if (!depth)
			return;
		const float  share = a_frame.nightClearing > 0.0f ? kClearingShare : 1.0f;
		const auto   getLeft = [&](float a_scale) { return Float3{ std::exp(-a_frame.night.x * a_scale), std::exp(-a_frame.night.y * a_scale), std::exp(-a_frame.night.z * a_scale) }; };
		const auto   left = getLeft(share);
		const auto   shown = getLeft(share * a_frame.absorptionScale);
		const Float4 transmission{ shown.x, shown.y, shown.z, -std::log(std::max(left.x * 0.2126f + left.y * 0.7152f + left.z * 0.0722f, 1e-6f)) };
		if (!Upload(context, handsConstants.Get(), transmission))
			return;
		const ComputeStateGuard guard(context);
		// The depth is still bound for drawing.
		context->OMSetRenderTargets(0, nullptr, nullptr);
		ID3D11Buffer* gameBuffer = cameraConstants.Get();
		context->CSSetConstantBuffers(0, 1, handsConstants.GetAddressOf());
		context->CSSetConstantBuffers(kGameConstantsSlot, 1, &gameBuffer);
		context->CSSetShaderResources(0, 1, &depth);
		D3D11_TEXTURE2D_DESC size{};
		targets->texture->GetDesc(&size);
		const std::array<ID3D11UnorderedAccessView*, 2> outputs{ targets->output, Exposure::GetDarkness(size) };
		context->CSSetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
		context->CSSetShader(handsShader.Get(), nullptr, 0);
		const auto& runtime = state->GetRuntimeData();
		const auto  width = static_cast<UINT>(std::ceil(a_frame.bufferSize[0] * GetUsedShare(runtime.dynamicResolutionWidthRatio)));
		const auto  height = static_cast<UINT>(std::ceil(a_frame.bufferSize[1] * GetUsedShare(runtime.dynamicResolutionHeightRatio)));
		context->Dispatch((width + kGroupSize - 1) / kGroupSize, (height + kGroupSize - 1) / kGroupSize, 1);
	}

	bool Draw(FrameData& a_frame, bool a_report)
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

		const auto& runtime = state->GetRuntimeData();
		const float usedWidth = GetUsedShare(runtime.dynamicResolutionWidthRatio);
		const float usedHeight = GetUsedShare(runtime.dynamicResolutionHeightRatio);
		const auto  width = static_cast<UINT>(std::ceil(a_frame.bufferSize[0] * usedWidth));
		const auto  height = static_cast<UINT>(std::ceil(a_frame.bufferSize[1] * usedHeight));

		CameraConstants camera;
		const bool      hasCamera = GetCamera(*state, usedWidth, usedHeight, camera) && Upload(context, cameraConstants.Get(), camera);
		if (!hasCamera)
			LogOnce("The world's camera is not in the game's table");
		if (!hasCamera || !Upload(context, constants.Get(), a_frame))
			return false;

		const Probe::Inputs report{ context, texture, output, depth, targets->gameConstants, cameraConstants.Get() };
		if (a_report)
			Probe::BeforeDraw(report, a_frame, width, height);

		const ComputeStateGuard guard(context);
		context->OMSetRenderTargets(0, nullptr, nullptr);
		ID3D11Buffer*                                  frameBuffer = constants.Get();
		ID3D11Buffer*                                  gameBuffer = cameraConstants.Get();
		const std::array<ID3D11UnorderedAccessView*, 2> outputs{ output, Exposure::GetDarkness(size) };
		const std::array<ID3D11ShaderResourceView*, 2> views{ depth, a_frame.hasNormals ? normalGloss : nullptr };
		context->CSSetConstantBuffers(0, 1, &frameBuffer);
		context->CSSetConstantBuffers(kGameConstantsSlot, 1, &gameBuffer);
		context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
		context->CSSetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
		context->CSSetShader(shader.Get(), nullptr, 0);

		context->Dispatch((width + kGroupSize - 1) / kGroupSize, (height + kGroupSize - 1) / kGroupSize, 1);
		if (outputs[1])
			Exposure::SetDrawn(usedWidth, usedHeight);
		if (a_report)
			Probe::AfterDraw(report);
		return true;
	}
}
