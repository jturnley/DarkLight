#include "Names.h"

#include "CreatureNames.h"
#include "Localization.h"

#include <detours/detours.h>

namespace DarkLight::Names
{
	namespace
	{
		using GetDisplayFullName = const char* (*)(RE::TESObjectREFR*);
		GetDisplayFullName original = nullptr;

		// The game and other plugins ask for names on any thread and may keep the pointer.
		std::shared_mutex               publishedLock;
		std::vector<Creature>           published;
		std::atomic<bool>               hasPublished = false;
		std::unordered_set<std::string> storage;

		const char* OnGetDisplayFullName(RE::TESObjectREFR* a_ref)
		{
			if (a_ref && hasPublished.load(std::memory_order_relaxed)) {
				const std::shared_lock lock(publishedLock);
				const auto             found = std::ranges::find(published, a_ref->GetFormID(), &Creature::actor);
				if (found != published.end() && found->name)
					return found->name;
			}
			return original(a_ref);
		}

		/** @brief What the running game calls the owner of a record, in its own language. */
		std::string_view GetGameName(RE::FormID a_localID, std::string_view a_plugin = "Skyrim.esm")
		{
			auto*       handler = RE::TESDataHandler::GetSingleton();
			const auto* npc = handler ? handler->LookupForm<RE::TESNPC>(a_localID, a_plugin) : nullptr;
			const char* name = npc ? npc->GetFullName() : nullptr;
			return name ? name : "";
		}

		std::string MakeVoidName(CreatureKind a_kind, std::string_view a_original)
		{
			using DarkLightCreatures::GetName;
			using DarkLightCreatures::Rename;
			using L10n::T;
			switch (a_kind) {
			case CreatureKind::kDraugr:
				{
					const Rename                 husk{ GetGameName(0x03B547), T("name_husk", "Void Husk") };
					const std::array<Rename, 10> ranks{ {
						husk,
						{ GetGameName(0x03B548), T("name_dead", "Void Dead") },
						{ GetGameName(0x04247B), T("name_shambler", "Void Shambler") },
						{ GetGameName(0x03B549), T("name_ghoul", "Void Ghoul") },
						{ GetGameName(0x04247C), T("name_wight", "Void Wight") },
						{ GetGameName(0x03B54A), T("name_squire", "Void Squire") },
						{ GetGameName(0x04247D), T("name_knight", "Void Knight") },
						{ GetGameName(0x02A6FE, "Dragonborn.esm"), T("name_hulking_husk", "Hulking Void Husk") },
						{ GetGameName(0x03B54B), T("name_lord", "Void Lord") },
						{ GetGameName(0x04247E), T("name_king", "Void King") },
					} };
					return GetName(a_original, ranks, husk);
				}
			case CreatureKind::kWispmother:
				return GetName(a_original, {}, { GetGameName(0x023ABD), T("name_maiden", "Void Maiden") });
			case CreatureKind::kWisp:
				return GetName(a_original, {}, { GetGameName(0x02C3C7), T("name_mote", "Void Mote") });
			default:
				return {};
			}
		}
	}

	void Install()
	{
		const REL::Relocation<std::uintptr_t> target{ REL::RelocationID(19354, 19781) };
		original = reinterpret_cast<GetDisplayFullName>(target.address());
		LONG result = DetourTransactionBegin();
		if (result == NO_ERROR) {
			result = DetourUpdateThread(GetCurrentThread());
			if (result == NO_ERROR)
				result = DetourAttach(reinterpret_cast<PVOID*>(&original), reinterpret_cast<PVOID>(OnGetDisplayFullName));
			if (result == NO_ERROR)
				result = DetourTransactionCommit();
			else
				DetourTransactionAbort();
		}
		if (result != NO_ERROR)
			logger::error("Could not hook the names (error {}); creatures keep their own", result);
	}

	std::string_view GetOriginal(RE::Actor& a_actor)
	{
		const char* name = original ? original(&a_actor) : nullptr;
		return name ? name : "";
	}

	const char* GetVoidName(CreatureKind a_kind, std::string_view a_original)
	{
		const std::string name = MakeVoidName(a_kind, a_original);
		return name.empty() ? nullptr : storage.insert(name).first->c_str();
	}

	void Publish(std::vector<Creature> a_creatures)
	{
		if (a_creatures == published)
			return;  // Only this thread writes
		const std::unique_lock lock(publishedLock);
		published = std::move(a_creatures);
		hasPublished.store(!published.empty(), std::memory_order_relaxed);
	}

	std::vector<Creature> GetPublished()
	{
		const std::shared_lock lock(publishedLock);
		return published;
	}
}
