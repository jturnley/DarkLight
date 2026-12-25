#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace DarkLightCreatures
{
	/** @brief A creature's name in the running game and what it is called as living darkness. */
	struct Rename
	{
		std::string_view original;
		std::string_view name;
	};

	/** @brief The word with a small first letter, as Russian writes it inside a name. Handles Latin and Russian text in UTF-8. */
	inline std::string LowerFirstLetter(std::string_view a_word)
	{
		std::string result(a_word);
		if (result.empty())
			return result;
		const auto first = static_cast<uint8_t>(result[0]);
		if (first >= 'A' && first <= 'Z') {
			result[0] = static_cast<char>(first + 0x20);
		} else if (first == 0xD0 && result.size() > 1) {
			const auto second = static_cast<uint8_t>(result[1]);
			if (second >= 0x90 && second <= 0x9F) {
				result[1] = static_cast<char>(second + 0x20);
			} else if (second >= 0xA0 && second <= 0xAF) {
				result[0] = static_cast<char>(0xD1);
				result[1] = static_cast<char>(second - 0x20);
			}
		}
		return result;
	}

	/**
	 * @brief Name of a creature that turned into living darkness, empty when it keeps its own.
	 * @param a_ranks Whole names, tried first.
	 * @param a_kind Replaced where it occurs inside any other name, so that ranks added by mods stay recognizable.
	 */
	inline std::string GetName(std::string_view a_original, std::span<const Rename> a_ranks, const Rename& a_kind)
	{
		if (a_original.empty())
			return {};
		if (const auto rank = std::ranges::find(a_ranks, a_original, &Rename::original); rank != a_ranks.end())
			return std::string(rank->name);
		if (a_kind.original.empty())
			return {};
		auto position = a_original.find(a_kind.original);
		if (position == std::string_view::npos)
			position = a_original.find(LowerFirstLetter(a_kind.original));
		if (position == std::string_view::npos)
			return {};
		std::string result(a_original);
		return result.replace(position, a_kind.original.size(), a_kind.name);
	}

	/** @brief Strength of a creature's darkness relative to level 1. */
	inline float GetLevelScale(uint16_t a_level, float a_growthPercent)
	{
		return 1.0f + 0.01f * a_growthPercent * static_cast<float>(std::max<uint16_t>(a_level, 1) - 1);
	}
}
