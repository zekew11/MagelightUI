// What the in-game test plugins (tools/*/ingame) need from the script extender, for Fallout 4 (F4SE, MG_TEST_FO4) and
// Skyrim (SKSE): the plugin record, a log of the plugin's own in the extender's log folder, and one call once the
// game's data is loaded, on the game's main thread. Never shipped to players.
//
//   MG_TEST_PLUGIN("MgA11yTest", OnDataLoaded)   at namespace scope, once per plugin
//   MgTest::log::info(...)                      the plugin's log (F4SE / SKSE <name>.log)
//   MgTest::kExtenderFolder                     "F4SE" or "SKSE", the folder under Data the extender's plugins sit in
//
// Include it before the Magelight header: CommonLib must precede <windows.h>.
#pragma once

#if defined(MG_TEST_FO4)

#include <F4SE/F4SE.h>

namespace MgTest
{
    namespace log = F4SE::log;
    inline constexpr const wchar_t* kExtenderFolder = L"F4SE";

    using DataLoadedFn = void (*)();
    inline DataLoadedFn g_onDataLoaded = nullptr;

    // F4SE sends kGameDataReady on a thread of its own, not the main thread (docs/FO4_RESEARCH.md 0.2): the call is
    // queued as one F4SE task, which runs on the main thread, as the host does with its own (CLAUDE.md invariant 1).
    inline void OnF4seMessage(F4SE::MessagingInterface::Message* m)
    {
        if (!m || m->type != F4SE::MessagingInterface::kGameDataReady || !g_onDataLoaded) return;
        if (!m->data) return;   // its bool: false when the data is about to reload (the host skips that one too)
        if (const auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask([] { g_onDataLoaded(); });
        else g_onDataLoaded();
    }

    inline bool Load(const F4SE::LoadInterface* f4se, DataLoadedFn onDataLoaded)
    {
        F4SE::Init(f4se);   // opens My Games\Fallout4\F4SE\<plugin name>.log
        g_onDataLoaded = onDataLoaded;
        if (const auto* messaging = F4SE::GetMessagingInterface()) messaging->RegisterListener(OnF4seMessage);
        return true;
    }
}

#define MG_TEST_PLUGIN(NAME, ON_DATA_LOADED)                                \
    F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {         \
        F4SE::PluginVersionData data{};                                     \
        data.PluginVersion({ 1, 0, 0, 0 });                                 \
        data.PluginName(NAME);                                              \
        data.AuthorName("Magelight UI");                                    \
        data.UsesAddressLibrary(true);                                      \
        data.UsesSigScanning(false);                                        \
        data.IsLayoutDependent(true);                                       \
        data.HasNoStructUse(false);                                         \
        data.CompatibleVersions({ F4SE::RUNTIME_1_10_984, F4SE::RUNTIME_1_11_240 });                \
        return data;                                                        \
    }();                                                                    \
    /* F4SE 0.6.23 (Old-Gen 1.10.163) loads through Query; 0.7.x never calls it. */     F4SE_EXPORT bool F4SEPlugin_Query(const F4SE::QueryInterface* a_f4se, F4SE::PluginInfo* a_info)     {                                                                               a_info->infoVersion = F4SE::PluginInfo::kVersion;                           a_info->name = NAME;                                                        a_info->version = 1;                                                        return !a_f4se->IsEditor() && a_f4se->RuntimeVersion() == F4SE::RUNTIME_1_10_163;     }                                                                           F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se) { return MgTest::Load(a_f4se, ON_DATA_LOADED); }

#else

#include <SKSE/SKSE.h>
#include <spdlog/sinks/basic_file_sink.h>

#include <filesystem>
#include <string>

namespace MgTest
{
    namespace log = SKSE::log;
    inline constexpr const wchar_t* kExtenderFolder = L"SKSE";

    using DataLoadedFn = void (*)();
    inline DataLoadedFn g_onDataLoaded = nullptr;

    inline void OnSkseMessage(SKSE::MessagingInterface::Message* m)
    {
        if (m && m->type == SKSE::MessagingInterface::kDataLoaded && g_onDataLoaded) g_onDataLoaded();
    }

    inline bool Load(const SKSE::LoadInterface* skse, const char* name, DataLoadedFn onDataLoaded)
    {
        SKSE::Init(skse);
        if (auto dir = SKSE::log::log_directory()) {
            const auto u = (*dir / (std::string(name) + ".log")).u8string();
            auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(
                std::string(reinterpret_cast<const char*>(u.data()), u.size()), true);
            auto logger = std::make_shared<spdlog::logger>(name, std::move(sink));
            logger->flush_on(spdlog::level::info);
            spdlog::set_default_logger(std::move(logger));
        }
        g_onDataLoaded = onDataLoaded;
        SKSE::GetMessagingInterface()->RegisterListener(OnSkseMessage);
        return true;
    }
}

#define MG_TEST_PLUGIN(NAME, ON_DATA_LOADED)                                           \
    SKSEPluginInfo(.Version = { 1, 0, 0, 0 }, .Name = NAME, .Author = "Magelight UI", .SupportEmail = "", \
                   .StructCompatibility = SKSE::StructCompatibility::Independent,      \
                   .RuntimeCompatibility = SKSE::VersionIndependence::AddressLibrary,  \
                   .MinimumSKSEVersion = { 2, 0, 0, 0 })                               \
    SKSEPluginLoad(const SKSE::LoadInterface* skse) { return MgTest::Load(skse, NAME, ON_DATA_LOADED); }

#endif
