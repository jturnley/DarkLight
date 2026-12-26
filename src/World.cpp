// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#include "World.h"

#include "Bodies.h"
#include "Bridge.h"
#include "Exposure.h"
#include "Probe.h"
#include "Renderer.h"
#include "Settings.h"

namespace DarkLight::World
{
	namespace
	{
		constexpr float kScanInterval = 0.5f;
		constexpr float kScanRadius = 6000.0f;
		constexpr float kPlaceDistance = 300.0f;
		constexpr float kPlayerCenterHeight = 70.0f;
		constexpr float kPlayerCoreRadius = 65.0f;
		constexpr float kNegativeLightCoreRadius = 16.0f;
		constexpr float kGameGamma = 1.6f;         // Encoding of the scene target in Community Shaders and its forks
		constexpr float kSmokeTimeWrap = 2000.0f;  // A whole number of the shader's noise cycles (0.35 per second)

		struct NegativeLight
		{
			RE::ObjectRefHandle handle;
			float               radius = 0.0f;
			Float3              color;
		};

		// Only the thread that renders touches these.
		std::vector<NegativeLight>                  negativeLights;
		std::vector<RE::NiPointer<RE::NiAVObject>>  hiddenLights;
		std::vector<RE::NiPoint3>                   placedLights;
		std::vector<std::pair<float, LightData>>    candidates;
		FrameData                                   frame{};
		float                                       scanTimer = 0.0f;
		float                                       smokeTime = 0.0f;
		bool                                        active = false;
		bool                                        drawn = false;

		std::atomic<bool>          placeRequested = false;
		std::atomic<bool>          clearRequested = false;
		std::atomic<std::uint32_t> lightCount = 0;
		std::atomic<std::uint32_t> bodyCount = 0;
		std::atomic<bool>          available = true;
		std::atomic<bool>          sceneChanged = false;

		class LoadingScreenWatcher : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (a_event && a_event->menuName == RE::LoadingMenu::MENU_NAME)
					sceneChanged = true;
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		bool IsTemporal()
		{
			auto* manager = RE::ImageSpaceManager::GetSingleton();
			if (!manager)
				return false;
			const auto* antiAliasing = REL::Module::IsVR() ? manager->GetVRRuntimeData()->BSImagespaceShaderISTemporalAA : manager->GetRuntimeData().BSImagespaceShaderISTemporalAA;
			return antiAliasing && antiAliasing->taaEnabled;
		}

		void ShowNegativeLights()
		{
			if (hiddenLights.empty())
				return;
			for (auto& light : hiddenLights)
				light->SetAppCulled(false);
			// The last reference to an unloaded light must be dropped on the main thread.
			if (auto* tasks = SKSE::GetTaskInterface())
				tasks->AddTask([lights = std::move(hiddenLights)]() mutable { lights.clear(); });
			hiddenLights = {};
		}

		void ScanNegativeLights()
		{
			ShowNegativeLights();
			negativeLights.clear();
			auto* tes = RE::TES::GetSingleton();
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!tes || !player)
				return;
			tes->ForEachReferenceInRange(player, kScanRadius, [&](RE::TESObjectREFR* a_ref) {
				constexpr auto kContinue = RE::BSContainer::ForEachResult::kContinue;
				auto*          base = a_ref ? a_ref->GetBaseObject() : nullptr;
				auto*          light = base ? base->As<RE::TESObjectLIGH>() : nullptr;
				if (!light || !light->data.flags.any(RE::TES_LIGHT_FLAGS::kNegative) || a_ref->IsDisabled() || a_ref->IsDeleted())
					return kContinue;

				constexpr float kColorScale = 1.0f / 255.0f;
				const auto&     color = light->data.color;
				negativeLights.push_back({ a_ref->CreateRefHandle(),
					std::clamp(static_cast<float>(light->data.radius) * a_ref->GetScale(), kMinRadius, kMaxRadius),
					{ color.red * kColorScale, color.green * kColorScale, color.blue * kColorScale } });
				// The game must not light the surroundings with it as well.
				const auto* extra = a_ref->extraList.GetByType<RE::ExtraLight>();
				auto*       lit = extra && extra->lightData ? extra->lightData->light.get() : nullptr;
				if (lit && !lit->GetAppCulled()) {
					lit->SetAppCulled(true);
					hiddenLights.emplace_back(lit);
				}
				return kContinue;
			});
		}

		void SelectLights(const Settings& a_settings, const RE::NiPoint3& a_eye)
		{
			candidates.clear();
			const auto add = [&](const RE::NiPoint3& a_position, float a_radius, const Float3& a_color, float a_coreRadius) {
				const Float3 absorption{ a_color.x * a_settings.strength, a_color.y * a_settings.strength, a_color.z * a_settings.strength };
				candidates.emplace_back(a_eye.GetDistance(a_position) - a_radius, LightData{ { a_position.x, a_position.y, a_position.z }, a_radius, absorption, a_coreRadius });
			};

			constexpr Float3 kWhite{ 1.0f, 1.0f, 1.0f };
			if (auto* player = RE::PlayerCharacter::GetSingleton(); player && a_settings.followPlayer)
				add(player->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, kPlayerCenterHeight }, a_settings.radius, kWhite, kPlayerCoreRadius);
			for (const auto& position : placedLights)
				add(position, a_settings.radius, kWhite, 0.0f);
			for (const auto& light : negativeLights) {
				if (const auto ref = light.handle.get(); ref && !ref->IsDisabled() && !ref->IsDeleted())
					add(ref->GetPosition(), light.radius, light.color, kNegativeLightCoreRadius);
			}

			const auto count = std::min<std::size_t>(candidates.size(), kMaxLights);
			std::ranges::partial_sort(candidates, candidates.begin() + static_cast<std::ptrdiff_t>(count), {}, [](const auto& a_entry) { return a_entry.first; });
			for (std::size_t i = 0; i < count; ++i)
				frame.lights[i] = candidates[i].second;
			frame.lightCount = static_cast<std::uint32_t>(count);
		}

		void Deactivate()
		{
			// A click that cannot be carried out now must not take effect in another place later.
			placeRequested = false;
			if (clearRequested.exchange(false))
				placedLights.clear();
			frame.lightCount = 0;
			frame.bodyCount = 0;
			frame.night = {};
			scanTimer = kScanInterval;
			if (!active)
				return;
			active = false;
			negativeLights.clear();
			ShowNegativeLights();
			Bodies::Stop();
		}

		void HandleRequests()
		{
			if (clearRequested.exchange(false))
				placedLights.clear();
			if (placeRequested.exchange(false)) {
				if (const auto* player = RE::PlayerCharacter::GetSingleton()) {
					if (placedLights.size() >= kMaxLights)
						placedLights.erase(placedLights.begin());
					const float heading = player->GetAngleZ();
					placedLights.push_back(player->GetPosition() + RE::NiPoint3{ std::sin(heading) * kPlaceDistance, std::cos(heading) * kPlaceDistance, kPlayerCenterHeight });
				}
			}
		}

		void BeforeWorld(const Settings& a_settings)
		{
			if (sceneChanged.exchange(false))
				Reset();
			const auto* camera = RE::Main::WorldRootCamera();
			auto*       ui = RE::UI::GetSingleton();
			if (!a_settings.enabled || !camera || !ui || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) || ui->IsMenuOpen(RE::MainMenu::MENU_NAME)) {
				Deactivate();
				return;
			}
			// Without a way to draw the darkness, lights and creatures would be hidden with nothing in their place.
			const bool ready = Renderer::IsReady();
			available.store(ready, std::memory_order_relaxed);
			if (!ready) {
				Deactivate();
				return;
			}
			active = true;

			const RE::NiPoint3 eye = camera->world.translate;
			const float        frameTime = std::clamp(RE::GetSecondsSinceLastFrame(), 0.0f, 0.1f);
			if (!ui->GameIsPaused())
				smokeTime = std::fmod(smokeTime + frameTime, kSmokeTimeWrap);
			HandleRequests();
			Bodies::Collect(eye, frameTime, frame);
			// It has no place in the world, so it would lie on the map too.
			if (ui->IsMenuOpen(RE::MapMenu::MENU_NAME))
				frame.night = {};

			scanTimer += frameTime;
			if (!a_settings.useNegativeLights) {
				negativeLights.clear();
				ShowNegativeLights();
				scanTimer = kScanInterval;
			} else if (scanTimer >= kScanInterval) {
				scanTimer = 0.0f;
				ScanNegativeLights();
			}
			SelectLights(a_settings, eye);
		}

		void AfterWorld(const Settings& a_settings)
		{
			static std::uint32_t frameIndex = 0;
			++frameIndex;
			if (frame.lightCount > 0 || frame.bodyCount > 0 || frame.night.x + frame.night.y + frame.night.z > 0.0f) {
				frame.haze = a_settings.haze;
				frame.directional = a_settings.directional;
				frame.glint = a_settings.glint;
				frame.shadowSteps = a_settings.shadowSteps;
				frame.frameIndex = IsTemporal() ? frameIndex : 0;
				frame.absorptionScale = a_settings.linearScene ? 1.0f : 1.0f / kGameGamma;
				frame.time = smokeTime;
				if (Renderer::Draw(frame, a_settings.diagnostics && Probe::IsDue()))
					drawn = true;
				else
					Deactivate();
			}
			lightCount.store(frame.lightCount, std::memory_order_relaxed);
			bodyCount.store(frame.bodyCount, std::memory_order_relaxed);
		}

		/** @brief The player's hands and what they hold, drawn over the finished world. Not in VR, where they are part of it. */
		struct RenderHands
		{
			static void thunk(bool a_first, bool a_second)
			{
				func(a_first, a_second);
				const auto* camera = RE::PlayerCamera::GetSingleton();
				if (std::exchange(drawn, false) && camera && camera->IsInFirstPerson())
					Renderer::DrawHands(frame);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct RenderWorld
		{
			static void thunk(bool a_unknown)
			{
				if (Settings::Get().diagnostics) {
					static std::uint32_t frames = 0;
					if (++frames % 60 == 0)
						Settings::LoadChanges();
				}
				const auto settings = Settings::Get();
				Exposure::Clear();
				drawn = false;
				BeforeWorld(settings);
				Bridge::BeginWorld();
				func(a_unknown);
				Bridge::EndWorld();
				AfterWorld(settings);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};
	}

	bool Install()
	{
		const bool                            newerLayout = REL::Module::IsAtLeast(REL::Version(1, 7, 99, 0));
		const REL::Relocation<std::uintptr_t> call{ REL::RelocationID(35560, 36559).address() + REL::Relocate<std::uintptr_t>(0x831, newerLayout ? 0x85E : 0x841, 0x791) };
		constexpr std::uint8_t                kCall = 0xE8;
		if (*reinterpret_cast<const std::uint8_t*>(call.address()) != kCall) {
			logger::error("The game's world rendering is not where it is expected in this version; Dark Light stays off");
			return false;
		}
		RenderWorld::func = SKSE::GetTrampoline().write_call<5>(call.address(), RenderWorld::thunk);
		if (!REL::Module::IsVR()) {
			const REL::Relocation<std::uintptr_t> hands{ REL::RelocationID(35560, 36559).address() + REL::Relocate<std::uintptr_t>(0x944, newerLayout ? 0x971 : 0x954) };
			if (*reinterpret_cast<const std::uint8_t*>(hands.address()) == kCall)
				RenderHands::func = SKSE::GetTrampoline().write_call<5>(hands.address(), RenderHands::thunk);
			else
				logger::warn("The player's hands are not drawn where it is expected in this version; the night leaves them bright");
		}
		logger::info("Ready");
		return true;
	}

	void WatchLoadingScreens()
	{
		static LoadingScreenWatcher watcher;
		if (auto* ui = RE::UI::GetSingleton())
			ui->AddEventSink<RE::MenuOpenCloseEvent>(&watcher);
	}

	void Reset()
	{
		placedLights.clear();
		Deactivate();
	}

	void PlaceAhead()
	{
		placeRequested = true;
	}

	void ClearPlaced()
	{
		clearRequested = true;
	}

	Status GetStatus()
	{
		return { lightCount.load(std::memory_order_relaxed), bodyCount.load(std::memory_order_relaxed), available.load(std::memory_order_relaxed) };
	}
}
