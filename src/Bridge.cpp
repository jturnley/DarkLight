// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#include "Bridge.h"

#include "Renderer.h"

#include "ShaderBridgeAPI.h"

namespace DarkLight::Bridge
{
	namespace
	{
		constexpr auto kPack = "DarkLight";
		constexpr auto kResource = "Body";
		constexpr int  kDrawOrder = 100;

		const ShaderBridge::Interface* bridge = nullptr;
		bool                           callbacksRegistered = false;
		int                            slot = -1;

		// Only the thread that renders touches these.
		std::unordered_set<const void*> black;
		ComPtr<ID3D11Buffer>            blackConstants;
		ComPtr<ID3D11Buffer>            replacedConstants;
		bool                            replaced = false;

		// Whether the suite's G-buffer is bound while lit meshes of the world are drawn.
		constexpr int kMaxChecks = 256;  // Draws looked at in one frame before giving up
		constexpr int kFramesToTurnOff = 30;
		bool          inWorld = false;
		bool          suiteSeen = false;
		int           checks = 0;
		std::atomic<int> framesWithout = 0;

		void CheckSuite(ID3D11DeviceContext* a_context)
		{
			++checks;
			auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
			auto* normals = renderer ? reinterpret_cast<ID3D11RenderTargetView*>(renderer->GetRuntimeData().renderTargets[Renderer::kNormalGloss].RTV) : nullptr;
			std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> bound{};
			a_context->OMGetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), nullptr);
			for (auto* target : bound) {
				if (target) {
					suiteSeen = suiteSeen || target == normals;
					target->Release();
				}
			}
		}

		ID3D11Buffer* GetBlackConstants()
		{
			if (!blackConstants) {
				// The key in the pack, which no other buffer left at the register can hold by chance.
				constexpr std::array<std::uint32_t, 4> kBlack{ 0x4B524144, 0x4847494C, 0x59444F42, 0x4B434C42 };
				const D3D11_BUFFER_DESC                desc{ .ByteWidth = sizeof(kBlack), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER };
				const D3D11_SUBRESOURCE_DATA           data{ .pSysMem = kBlack.data() };
				if (auto* device = Renderer::GetDevice())
					device->CreateBuffer(&desc, &data, blackConstants.GetAddressOf());
			}
			return blackConstants.Get();
		}

		void Restore(ID3D11DeviceContext* a_context)
		{
			if (!replaced)
				return;
			a_context->PSSetConstantBuffers(static_cast<UINT>(slot), 1, replacedConstants.GetAddressOf());
			replacedConstants.Reset();
			replaced = false;
		}

		void OnSetupGeometry(const ShaderBridge::DrawInfo* a_info, void*)
		{
			if (black.empty() || !a_info->context || !black.contains(a_info->geometry))
				return;
			auto* context = static_cast<ID3D11DeviceContext*>(a_info->context);
			auto* constants = GetBlackConstants();
			if (!constants)
				return;
			Restore(context);
			context->PSGetConstantBuffers(static_cast<UINT>(slot), 1, replacedConstants.ReleaseAndGetAddressOf());
			context->PSSetConstantBuffers(static_cast<UINT>(slot), 1, &constants);
			replaced = true;
		}

		void OnRestoreGeometry(const ShaderBridge::DrawInfo* a_info, void*)
		{
			if (!a_info->context)
				return;
			auto* context = static_cast<ID3D11DeviceContext*>(a_info->context);
			if (inWorld && !suiteSeen && checks < kMaxChecks)
				CheckSuite(context);
			Restore(context);
		}
	}

	void Connect()
	{
		if (REL::Module::IsVR()) {
			// Shader Bridge does not know VR's own constant buffers and could hand out one that is taken.
			logger::info("Shader Bridge does not support VR; meshes cannot be drawn black");
			return;
		}
		using GetInterface = const ShaderBridge::Interface* (*)(std::uint32_t);
		const auto module = GetModuleHandleW(L"ShaderBridge.dll");
		const auto get = module ? reinterpret_cast<GetInterface>(GetProcAddress(module, "ShaderBridge_GetInterface")) : nullptr;
		bridge = get ? get(ShaderBridge::kInterfaceVersion) : nullptr;
		if (!bridge) {
			logger::warn("Shader Bridge {}; meshes cannot be drawn black", module ? "is too old" : "is not installed");
			return;
		}
		slot = bridge->GetRegister(kPack, kResource, ShaderBridge::kLighting);
		if (slot < 0) {
			logger::warn("Shader Bridge {} has no room for the black body in this shader suite (see ShaderBridge.log); meshes cannot be drawn black", bridge->GetBridgeVersion());
			return;
		}
		const int setup = bridge->RegisterDraw("Dark Light", ShaderBridge::kLighting, ShaderBridge::kAfterSetupGeometry, OnSetupGeometry, nullptr, kDrawOrder);
		const int restore = bridge->RegisterDraw("Dark Light", ShaderBridge::kLighting, ShaderBridge::kBeforeRestoreGeometry, OnRestoreGeometry, nullptr, kDrawOrder);
		callbacksRegistered = setup && restore;
		logger::info("Shader Bridge {}: constant buffer {}, draw callbacks {}", bridge->GetBridgeVersion(), slot, callbacksRegistered ? "registered" : "refused");
	}

	bool CanDrawBlack()
	{
		if (!callbacksRegistered || !IsSuiteDrawing())
			return false;
		const int status = bridge->GetStatus(kPack, ShaderBridge::kLighting);
		// Unknown means that the cached shaders, which already hold the code, are in use.
		return status == ShaderBridge::kUnknown || status == ShaderBridge::kInjected || status == ShaderBridge::kSkipped;
	}

	bool IsSuiteDrawing()
	{
		return framesWithout.load(std::memory_order_relaxed) < kFramesToTurnOff;
	}

	void BeginWorld()
	{
		inWorld = true;
		suiteSeen = false;
		checks = 0;
	}

	void EndWorld()
	{
		inWorld = false;
		// Without a draw to look at, the last answer stands.
		if (suiteSeen)
			framesWithout = 0;
		else if (checks > 0 && framesWithout < kFramesToTurnOff)
			++framesWithout;
	}

	void ClearBlack()
	{
		black.clear();
	}

	void AddBlack(const RE::BSGeometry* a_geometry)
	{
		black.insert(a_geometry);
	}
}
