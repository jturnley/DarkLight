#pragma once

#include "Creatures.h"

// Creatures of living darkness have names of their own while they are changed. Only what the game shows is replaced: no record is touched.
namespace DarkLight::Names
{
	struct Creature
	{
		RE::FormID    actor = 0;
		const char*   name = nullptr;  // Null keeps the creature's own
		std::uint16_t level = 0;

		bool operator==(const Creature&) const = default;
	};

	void Install();

	/** @brief The name the game itself has for a creature. */
	std::string_view GetOriginal(RE::Actor& a_actor);
	/** @brief Its name as living darkness, valid for the whole game, or null when it keeps its own. */
	const char* GetVoidName(CreatureKind a_kind, std::string_view a_original);

	void                  Publish(std::vector<Creature> a_creatures);
	std::vector<Creature> GetPublished();
}
