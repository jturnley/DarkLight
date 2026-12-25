#include "Settings.h"

#include <nlohmann/json.hpp>

namespace DarkLight
{
	namespace
	{
		constexpr auto kPath = "Data/SKSE/Plugins/DarkLight.json";

		std::mutex settingsLock;
		Settings   current;

		// Calls a_visit(name, member) for every setting, so that loading and saving cannot disagree.
		void VisitSettings(auto& a_settings, auto&& a_visit)
		{
			a_visit("Enabled", a_settings.enabled);
			a_visit("UseNegativeLights", a_settings.useNegativeLights);
			a_visit("FollowPlayer", a_settings.followPlayer);
			a_visit("Radius", a_settings.radius);
			a_visit("Strength", a_settings.strength);
			a_visit("Haze", a_settings.haze);
			a_visit("Directional", a_settings.directional);
			a_visit("Glint", a_settings.glint);
			a_visit("ShadowSteps", a_settings.shadowSteps);
			a_visit("ShroudDraugr", a_settings.shroudDraugr);
			a_visit("ShroudWispmothers", a_settings.shroudWispmothers);
			a_visit("ShroudWisps", a_settings.shroudWisps);
			a_visit("ShroudReach", a_settings.shroudReach);
			a_visit("ShroudStrength", a_settings.shroudStrength);
			a_visit("ShroudLevelGrowth", a_settings.shroudLevelGrowth);
			a_visit("SmokeReach", a_settings.smokeReach);
			a_visit("SmokeDensity", a_settings.smokeDensity);
			a_visit("EyeColorRed", a_settings.eyeColor.x);
			a_visit("EyeColorGreen", a_settings.eyeColor.y);
			a_visit("EyeColorBlue", a_settings.eyeColor.z);
			a_visit("EyeBrightness", a_settings.eyeBrightness);
			a_visit("LinearScene", a_settings.linearScene);
		}

		void Sanitize(Settings& a_settings)
		{
			const Settings defaults;
			const auto     limit = [](float& a_value, float a_default, float a_min, float a_max) {
				a_value = std::clamp(std::isfinite(a_value) ? a_value : a_default, a_min, a_max);
			};
			limit(a_settings.radius, defaults.radius, kMinRadius, kMaxRadius);
			limit(a_settings.strength, defaults.strength, 0.0f, kMaxStrength);
			limit(a_settings.haze, defaults.haze, 0.0f, kMaxHaze);
			limit(a_settings.directional, defaults.directional, 0.0f, 1.0f);
			limit(a_settings.glint, defaults.glint, 0.0f, kMaxGlint);
			a_settings.shadowSteps = std::min(a_settings.shadowSteps, kMaxShadowSteps);
			limit(a_settings.shroudReach, defaults.shroudReach, 0.0f, kMaxShroudReach);
			limit(a_settings.shroudStrength, defaults.shroudStrength, 0.0f, kMaxStrength);
			limit(a_settings.shroudLevelGrowth, defaults.shroudLevelGrowth, 0.0f, kMaxLevelGrowth);
			limit(a_settings.smokeReach, defaults.smokeReach, 0.0f, kMaxSmokeReach);
			limit(a_settings.smokeDensity, defaults.smokeDensity, 0.0f, kMaxSmokeDensity);
			limit(a_settings.eyeColor.x, defaults.eyeColor.x, 0.0f, 1.0f);
			limit(a_settings.eyeColor.y, defaults.eyeColor.y, 0.0f, 1.0f);
			limit(a_settings.eyeColor.z, defaults.eyeColor.z, 0.0f, 1.0f);
			limit(a_settings.eyeBrightness, defaults.eyeBrightness, 0.0f, kMaxEyeBrightness);
		}
	}

	Settings Settings::Get()
	{
		const std::scoped_lock lock(settingsLock);
		return current;
	}

	void Settings::Set(const Settings& a_settings)
	{
		Settings checked = a_settings;
		Sanitize(checked);
		const std::scoped_lock lock(settingsLock);
		current = checked;
	}

	void Settings::Load()
	{
		Settings      loaded;
		std::ifstream file(kPath);
		if (!file) {
			logger::info("No {}, using the default settings", kPath);
			return;
		}
		const auto data = nlohmann::json::parse(file, nullptr, false);
		if (!data.is_object()) {
			logger::error("{} is damaged, using the default settings", kPath);
			return;
		}
		VisitSettings(loaded, [&]<class T>(const char* a_name, T& a_value) {
			const auto found = data.find(a_name);
			if (found == data.end())
				return;
			if constexpr (std::is_same_v<T, bool>) {
				if (found->is_boolean())
					a_value = found->template get<bool>();
			} else if constexpr (std::is_same_v<T, std::uint32_t>) {
				if (found->is_number_unsigned())
					a_value = static_cast<std::uint32_t>(std::min<std::uint64_t>(found->template get<std::uint64_t>(), kMaxShadowSteps));
			} else if (found->is_number()) {
				a_value = found->template get<float>();
			}
		});
		Set(loaded);
	}

	void Settings::Save()
	{
		auto                   settings = Get();
		nlohmann::ordered_json data;
		VisitSettings(settings, [&](const char* a_name, const auto& a_value) { data[a_name] = a_value; });
		std::ofstream file(kPath, std::ios::trunc);
		file << data.dump(1, '\t') << '\n';
		file.flush();
		if (!file)
			logger::error("Could not save {}", kPath);
	}
}
