// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#include "Menu.h"

#include "Bridge.h"
#include "Localization.h"
#include "Settings.h"
#include "World.h"

#include "SKSEMenuFramework.h"

namespace DarkLight::Menu
{
	namespace
	{
		namespace UI = ImGuiMCP;
		using L10n::L;
		using L10n::T;

		void Hint(const char* a_text)
		{
			if (UI::IsItemHovered() && UI::BeginTooltip()) {
				constexpr float kWrapWidth = 480.0f;
				UI::PushTextWrapPos(kWrapWidth);
				UI::TextUnformatted(a_text);
				UI::PopTextWrapPos();
				UI::EndTooltip();
			}
		}

		// Edits a copy and saves once a slider is let go.
		void EditSettings(bool (*a_draw)(Settings&))
		{
			static bool unsaved = false;
			auto        settings = Settings::Get();
			if (a_draw(settings)) {
				Settings::Set(settings);
				unsaved = true;
			}
			if (unsaved && !UI::IsAnyItemActive()) {
				Settings::Save();
				unsaved = false;
			}
		}

		void DrawStatus()
		{
			const auto status = World::GetStatus();
			UI::Text(T("status", "Now: dark lights %u, bodies of darkness %u"), status.lights, status.bodies);
			if (!status.available)
				UI::TextWrapped("%s", T("status_not_drawn", "The darkness cannot be drawn. DarkLight.log says why."));
			else if (!Bridge::CanDrawBlack())
				UI::TextWrapped("%s", T("status_no_bridge", "Shader Bridge is missing or has no room in this shader suite, so meshes cannot be drawn pure black for other mods. DarkLight.log and ShaderBridge.log say why."));
			UI::Separator();
		}

		bool DrawLightSettings(Settings& settings)
		{
			bool changed = false;
			changed |= UI::Checkbox(L("enabled", "Enabled"), &settings.enabled);
			Hint(T("enabled_tooltip", "Off, nothing is darkened, for other mods that use Dark Light too."));
			changed |= UI::Checkbox(L("use_negative_lights", "Use Negative Lights"), &settings.useNegativeLights);
			Hint(T("use_negative_lights_tooltip", "Lights placed by mods with the Negative flag absorb light. Their color sets which colors they absorb: white absorbs all of them."));
			changed |= UI::Checkbox(L("follow_player", "Surround the Player"), &settings.followPlayer);
			Hint(T("follow_player_tooltip", "Keeps a source of darkness on the player."));
			if (UI::Button(L("place", "Place Darkness Ahead")))
				World::PlaceAhead();
			UI::SameLine();
			if (UI::Button(L("clear", "Remove Placed Darkness")))
				World::ClearPlaced();
			changed |= UI::SliderFloat(L("radius", "Radius"), &settings.radius, kMinRadius, kMaxRadius, "%.0f", UI::ImGuiSliderFlags_AlwaysClamp);
			Hint(T("radius_tooltip", "Reach of placed darkness and of the player's, in game units. Negative lights use their own radius."));
			changed |= UI::SliderFloat(L("strength", "Strength"), &settings.strength, 0.0f, kMaxStrength, "%.2f", UI::ImGuiSliderFlags_AlwaysClamp);
			Hint(T("strength_tooltip", "How much light is absorbed. High values reach full black."));
			UI::Separator();
			if (UI::Button(L("reset", "Restore Defaults"))) {
				settings = {};
				changed = true;
			}
			return changed;
		}

		bool DrawLookSettings(Settings& settings)
		{
			bool changed = false;
			changed |= UI::SliderFloat(L("haze", "Haze"), &settings.haze, 0.0f, kMaxHaze, "%.2f", UI::ImGuiSliderFlags_AlwaysClamp);
			Hint(T("haze_tooltip", "Darkness of the air itself, seen as a dark cloud around the source. 0 darkens surfaces only."));
			changed |= UI::SliderFloat(L("directional", "Directional"), &settings.directional, 0.0f, 1.0f, "%.2f", UI::ImGuiSliderFlags_AlwaysClamp);
			Hint(T("directional_tooltip", "At 1 only surfaces facing the source darken, like a lamp in reverse. At 0 every surface in reach does."));
			changed |= UI::SliderFloat(L("glint", "Dark Glint"), &settings.glint, 0.0f, kMaxGlint, "%.2f", UI::ImGuiSliderFlags_AlwaysClamp);
			Hint(T("glint_tooltip", "Black highlights on smooth and wet surfaces, where a normal light would shine."));
			constexpr std::uint32_t kNoShadowSteps = 0;
			changed |= UI::SliderScalar(L("shadow_steps", "Shadow Steps"), UI::ImGuiDataType_U32, &settings.shadowSteps, &kNoShadowSteps, &kMaxShadowSteps, "%u", UI::ImGuiSliderFlags_AlwaysClamp);
			Hint(T("shadow_steps_tooltip", "Objects on screen shield what is behind them from the darkness. More steps are more precise and cost more. 0 turns this off."));
			changed |= UI::Checkbox(L("linear_scene", "Linear Scene"), &settings.linearScene);
			Hint(T("linear_scene_tooltip", "For shader suites that light the scene in linear color all the way through. Turn it on only if the darkness looks too weak in its outer parts."));
			return changed;
		}

		void __stdcall DrawLights()
		{
			DrawStatus();
			EditSettings(DrawLightSettings);
		}

		void __stdcall DrawLook()
		{
			EditSettings(DrawLookSettings);
		}
	}

	void Register()
	{
		if (!SKSEMenuFramework::IsInstalled() || !GetMenuFrameworkModule()) {
			logger::info("SKSE Menu Framework is not installed; settings can be changed in Data/SKSE/Plugins/DarkLight.json");
			return;
		}
		SKSEMenuFramework::SetSection(T("name", "Dark Light"));
		SKSEMenuFramework::AddSectionItem(T("section_lights", "Dark lights"), DrawLights);
		SKSEMenuFramework::AddSectionItem(T("section_look", "Look"), DrawLook);
	}
}
