#pragma once

// Follows the game's frame: gathers the sources of darkness before the world is drawn and dims the image after it.
namespace DarkLight::World
{
	/** @brief Wraps the game's world rendering. Call once every plugin has placed its own hooks. */
	bool Install();
	/** @brief Forgets placed darkness and changed creatures when the player goes somewhere else. */
	void WatchLoadingScreens();
	/** @brief Forgets everything that belongs to the running game, for a load or a new game. */
	void Reset();

	// Requests from the menu, carried out at the start of the next frame.
	void PlaceAhead();
	void ClearPlaced();
	void ToggleTarget();

	struct Status
	{
		std::uint32_t lights = 0;
		std::uint32_t creatures = 0;
		bool          available = true;
	};
	Status GetStatus();
}
