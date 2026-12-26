// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#include "Bodies.h"

#include "BodyData.h"
#include "Bridge.h"

namespace DarkLight::Bodies
{
	namespace
	{
		struct Provider
		{
			std::string             name;
			DarkLightAPI::Callbacks callbacks;
			void*                   user;
		};

		std::vector<Provider> providers;
		std::mutex            providerLock;
		std::atomic<bool>     enabled = false;
		FrameData*            collecting = nullptr;  // The frame being filled, on the thread that renders
		bool                  collected = false;

		std::vector<Provider> GetProviders()
		{
			const std::scoped_lock lock(providerLock);
			return providers;
		}

		int Register(const char* a_name, const DarkLightAPI::Callbacks* a_callbacks, void* a_user)
		{
			if (!a_callbacks || !a_callbacks->collect || !a_callbacks->stop)
				return 0;
			const std::scoped_lock lock(providerLock);
			providers.push_back({ a_name ? a_name : "?", *a_callbacks, a_user });
			logger::info("{} adds bodies of darkness", providers.back().name);
			return 1;
		}

		int AddToFrame(const DarkLightAPI::Body* a_body)
		{
			return collecting && a_body && AddBody(*collecting, *a_body) ? 1 : 0;
		}

		void BlackenMesh(const void* a_geometry)
		{
			if (collecting && a_geometry)
				Bridge::AddBlack(static_cast<const RE::BSGeometry*>(a_geometry));
		}

		void DimWorld(const float a_absorption[3], float a_clearing)
		{
			if (!collecting || !a_absorption)
				return;
			const Float3 night{ a_absorption[0], a_absorption[1], a_absorption[2] };
			const auto   isUsable = [](float a_value) { return std::isfinite(a_value) && a_value >= 0.0f; };
			if (!isUsable(night.x) || !isUsable(night.y) || !isUsable(night.z) || !isUsable(a_clearing))
				return;
			const auto sum = [](const Float3& a_light) { return a_light.x + a_light.y + a_light.z; };
			if (sum(night) > sum(collecting->night)) {
				collecting->night = night;
				collecting->nightClearing = a_clearing;
			}
		}

		constexpr DarkLightAPI::Interface kInterface{ DarkLightAPI::kInterfaceVersion, Register, AddToFrame, BlackenMesh, DimWorld };
	}

	void Collect(const RE::NiPoint3& a_eye, float a_frameTime, FrameData& a_frame)
	{
		a_frame.bodyCount = 0;
		a_frame.night = {};
		a_frame.nightClearing = 0.0f;
		Bridge::ClearBlack();
		const DarkLightAPI::FrameInfo info{ sizeof(info), Bridge::CanDrawBlack(), { a_eye.x, a_eye.y, a_eye.z }, a_frameTime };
		collecting = &a_frame;
		collected = true;
		for (const auto& provider : GetProviders())
			provider.callbacks.collect(&info, provider.user);
		collecting = nullptr;
	}

	void Stop()
	{
		Bridge::ClearBlack();
		if (!collected)
			return;
		collected = false;
		for (const auto& provider : GetProviders())
			provider.callbacks.stop(provider.user);
	}

	void Enable()
	{
		enabled = true;
	}

	const DarkLightAPI::Interface* GetInterface(std::uint32_t a_version)
	{
		return enabled && a_version <= DarkLightAPI::kInterfaceVersion ? &kInterface : nullptr;
	}
}

extern "C" __declspec(dllexport) const DarkLightAPI::Interface* DarkLight_GetInterface(std::uint32_t a_version)
{
	return DarkLight::Bodies::GetInterface(a_version);
}
