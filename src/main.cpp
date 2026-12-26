// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Saint. With the Modding and Linking exceptions in EXCEPTIONS.md.

#include "Bodies.h"
#include "Bridge.h"
#include "Exposure.h"
#include "Localization.h"
#include "Menu.h"
#include "Settings.h"
#include "World.h"

namespace
{
	void InitializeLog()
	{
		try {
			auto path = logger::log_directory();
			if (!path)
				return;
			*path /= "DarkLight.log";
			auto log = std::make_shared<spdlog::logger>("global", std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true));
			log->set_level(spdlog::level::info);
			log->flush_on(spdlog::level::info);
			log->set_pattern("[%H:%M:%S.%e] [%l] %v");
			spdlog::set_default_logger(std::move(log));
		} catch (const std::exception&) {
			// A locked file, or a folder name outside the system's code page: the plugin works without a log.
		}
	}

	/** @brief The Open Shaders build that carries the same feature would darken everything twice. */
	bool IsBuiltIntoShaders()
	{
		std::error_code error;
		return std::filesystem::exists("Data/Shaders/Features/DarkLight.ini", error);
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_message)
	{
		using namespace DarkLight;
		// In VR some shader suites turn the image into linear light as soon as the world is drawn. Hooking before them runs this pass first.
		// Elsewhere it runs last, over everything the suites draw into the world.
		const bool hookFirst = REL::Module::IsVR();
		switch (a_message->type) {
		case SKSE::MessagingInterface::kPostLoad:
			if (hookFirst && World::Install())
				Bodies::Enable();
			break;
		case SKSE::MessagingInterface::kPostPostLoad:
			Settings::Load();
			break;
		case SKSE::MessagingInterface::kDataLoaded:
			L10n::Load();  // The game has read its language only by now
			Menu::Register();
			Bridge::Connect();
			World::WatchLoadingScreens();
			Exposure::Install();
			if (!hookFirst && World::Install())
				Bodies::Enable();
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			World::Reset();
			break;
		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	InitializeLog();
	SKSE::Init(a_skse, { .log = false, .trampoline = true, .trampolineSize = 64 });
	const auto* plugin = SKSE::PluginDeclaration::GetSingleton();
	logger::info("{} {} on Skyrim {}", plugin->GetName(), plugin->GetVersion().string("."sv), REL::Module::get().version().string("."sv));
	if (IsBuiltIntoShaders()) {
		logger::warn("The installed shaders already contain Dark Light; this plugin stays off");
		return true;
	}
	return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
}
