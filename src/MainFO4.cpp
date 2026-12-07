// Magelight UI — F4SE plugin entry (Fallout 4 AE 1.11.240, NG 1.10.984, OG 1.10.163 through F4SEPlugin_Query; main.cpp
// is the Skyrim one, kept unbuilt for upstream merges).
//
// Load order of operations, as on Skyrim: logging first, Papyrus natives registered unconditionally (scripts must find
// them even when the runtime is missing), crash telemetry armed, the platform logged, the Ultralight runtime preloaded
// (inert-not-crashy when absent), then the messaging listener: the input sink at the earliest device-manager moment,
// the graphics adapters and the Present hook once the game data is ready, UI mode force-exited at every load
// boundary, world-ready + the version gate at kPostLoadGame / kNewGame. The host itself is Magelight.cpp; the exported
// API tables are MagelightApiExport.cpp.

#include <F4SE/F4SE.h>
#include <REL/REL.h>
#include <spdlog/sinks/base_sink.h>

#include <share.h>
#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <format>
#include <mutex>
#include <stdexcept>
#include <string>

#include "Game.h"
#include "Magelight.h"
#include "MagelightGameTask.h"
#include "MagelightPapyrus.h"
#include "MagelightSysInfo.h"

namespace Magelight::Game
{
    void SetTaskMainThread(DWORD id) noexcept;   // GameFO4.cpp: the thread a task must run on (AddTask)
}

// The plugin record F4SE 0.7.x reads before loading (F4SEPlugin_Version). The version derives from CMake
// (PLUGIN_VERSION_MAJOR/MINOR/PATCH/BUILD, PortingPlan.md D6), the single source of truth. Address-library ids only:
// AE 1.11.240 (D1), NG 1.10.984 (Phase 10b) and OG 1.10.163 (Phase 10c); the seam picks each runtime's ids
// (GameFO4.cpp RuntimeId). OG's F4SE 0.6.23 never reads this record: it loads through F4SEPlugin_Query below.
F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
    F4SE::PluginVersionData data{};
    data.PluginVersion({ PLUGIN_VERSION_MAJOR, PLUGIN_VERSION_MINOR, PLUGIN_VERSION_PATCH, PLUGIN_VERSION_BUILD });
    data.PluginName("Magelight");
    data.AuthorName("Severause");
    data.UsesAddressLibrary(true);
    data.UsesSigScanning(false);
    data.IsLayoutDependent(true);
    data.HasNoStructUse(false);
    data.CompatibleVersions({ F4SE::RUNTIME_1_10_984, F4SE::RUNTIME_1_11_240 });
    return data;
}();

// F4SE 0.6.23 (Old-Gen) loads a plugin through Query then Load, and has no preload phase (PreloadRuntime runs in
// Load on every runtime). F4SE 0.7.x never calls this. Old-Gen 1.10.163 only, and never the Creation Kit.
F4SE_EXPORT bool F4SEPlugin_Query(const F4SE::QueryInterface* a_f4se, F4SE::PluginInfo* a_info)
{
    a_info->infoVersion = F4SE::PluginInfo::kVersion;
    a_info->name = "Magelight";
    a_info->version = (PLUGIN_VERSION_MAJOR << 24) | (PLUGIN_VERSION_MINOR << 16) | (PLUGIN_VERSION_PATCH << 8) | PLUGIN_VERSION_BUILD;
    return !a_f4se->IsEditor() && a_f4se->RuntimeVersion() == F4SE::RUNTIME_1_10_163;
}

// A file sink opened by its wide path. spdlog's file sinks take a narrow name and open it through the ANSI code page,
// and path::string() throws for a profile folder that code page cannot spell.
class WideFileSink final : public spdlog::sinks::base_sink<std::mutex>
{
public:
    explicit WideFileSink(const std::filesystem::path& path) : m_file(_wfsopen(path.c_str(), L"wb", _SH_DENYNO))
    {
        if (!m_file) throw std::runtime_error("cannot open " + Magelight::SysInfo::ForLog(path));
    }
    ~WideFileSink() override { std::fclose(m_file); }

protected:
    void sink_it_(const spdlog::details::log_msg& msg) override
    {
        spdlog::memory_buf_t buf;
        formatter_->format(msg, buf);
        std::fwrite(buf.data(), 1, buf.size(), m_file);
    }
    void flush_() override { std::fflush(m_file); }

private:
    std::FILE* m_file;
};

static void InitializeLogging()
{
    std::filesystem::path logPath;
    if (auto dir = MgLog::log_directory()) {   // My Games\Fallout4\F4SE
        logPath = *dir / PLUGIN_NAME;
    } else {
        logPath = std::filesystem::path("Data/F4SE/Plugins") / PLUGIN_NAME;
    }
    logPath += ".log";

    try {
        std::error_code ec;
        std::filesystem::create_directories(logPath.parent_path(), ec);
        auto sink = std::make_shared<WideFileSink>(logPath);
        auto log = std::make_shared<spdlog::logger>("global log", std::move(sink));
        // Info by default (Magelight.json "logLevel" changes it); every line is flushed, so a crash keeps it.
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::trace);
        spdlog::set_default_logger(std::move(log));
        // The thread id makes the one-thread rules (invariants 1 and 2) checkable from a log.
        spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%L] [%t] %v");
    } catch (const std::exception& e) {
        F4SE::stl::report_and_fail(std::format("Magelight: failed to create log file: {}", e.what()));
    }
}

static DWORD s_mainThread = 0;   // F4SE's plugin-load thread: the game's main thread (docs/FO4_RESEARCH.md 0.2)

static void HandleF4SEMessage(std::uint32_t type, bool data, const std::string& saveName)
{
    // The main thread: a load-boundary exit's posts go through the pump (MagelightGameTask.h).
    Magelight::GameTask::Scope pumpScope;
    switch (type) {
    case F4SE::MessagingInterface::kInputLoaded:
        // Earliest moment the device manager exists — see RegisterInputSink.
        Magelight::RegisterInputSink();
        break;
    case F4SE::MessagingInterface::kGameDataReady:
        // F4SE's kDataLoaded. It carries a bool: true once the data is loaded (false when it is about to reload).
        if (!data) break;
        Magelight::SysInfo::LogGraphicsAdapters();
        Magelight::DetectImeHosts();
        Magelight::InstallHook();
        Magelight::RegisterInputSink();
        break;
    case F4SE::MessagingInterface::kPreLoadGame:
        MgLog::info("Magelight: kPreLoadGame ('{}')", saveName);
        Magelight::DropHeldWorldReady();
        // Never carry UI mode (suspended controls, cursor menu) across a load.
        Magelight::ForceExitUIMode();
        break;
    case F4SE::MessagingInterface::kPostLoadGame:
    case F4SE::MessagingInterface::kNewGame:
        Magelight::ForceExitUIMode();
        if (type == F4SE::MessagingInterface::kPostLoadGame) {
            MgLog::info("Magelight: kPostLoadGame (success {})", data);
            if (!data) break;   // a load that failed leaves the game where it was
        }
        if (Magelight::Game::IsMenuOpen(Magelight::Game::Menu::kMain)) {
            // No world under the Main Menu yet (kNewGame comes from it, before it closes; F4SE also sends a
            // Pre/PostLoadGame pair there with no load): the frame loop takes the ready once it closes.
            MgLog::info("Magelight: message {} with the Main Menu open", type);
            Magelight::HoldWorldReady();
            break;
        }
        Magelight::DropHeldWorldReady();
        Magelight::NotifyWorldReady();
        Magelight::ShowVersionGateIfNeeded();
        break;
    default:
        break;
    }
}

// Unlike SKSE's, F4SE's messages do not all come on the main thread (0.2; the Phase 1 run): kGameDataReady and
// kGameLoaded come on one other thread, kPreLoadGame and kPostLoadGame on a third, while the loading thread presents.
// The host's handlers expect the main thread (invariants 1 and 2), so those are run there through F4SE's task queue,
// once the main thread is back in its frame loop: after the load, for kPreLoadGame too (its UI-mode exit then runs
// after the load, with kPostLoadGame's own ForceExitUIMode). The startup messages, which install the Present hook,
// go through Game::AddStartupTask (Game.h).
// What a message carries is copied before it is deferred: kGameDataReady's and kPostLoadGame's bool ride in the
// pointer itself (F4SE passes (void*)value), kPreLoadGame's data is the save's name, which may not outlive the call.
static void OnF4SEMessage(F4SE::MessagingInterface::Message* msg)
{
    if (!msg) return;
    const std::uint32_t type = msg->type;
    const bool data = msg->data != nullptr;
    std::string saveName;
    if (type == F4SE::MessagingInterface::kPreLoadGame && msg->data && msg->dataLen) {
        saveName.assign(static_cast<const char*>(msg->data), strnlen(static_cast<const char*>(msg->data), msg->dataLen));
    }
    // Before the deferral: the stall watchdog must know of the load now, not once it is over.
    if (type == F4SE::MessagingInterface::kPreLoadGame) Magelight::NoteLoadBegun();
    const DWORD from = GetCurrentThreadId();
    if (from == s_mainThread) {
        HandleF4SEMessage(type, data, saveName);
        return;
    }
    switch (type) {
    case F4SE::MessagingInterface::kInputLoaded:
    case F4SE::MessagingInterface::kGameDataReady:
    case F4SE::MessagingInterface::kPreLoadGame:
    case F4SE::MessagingInterface::kPostLoadGame:
    case F4SE::MessagingInterface::kNewGame:
        break;
    default:
        return;
    }
    MgLog::info("Magelight: F4SE message {} came on thread {}; handled on the main thread", type, from);
    // The startup messages install the Present hook, and only a main-thread Present runs a held task: theirs run
    // wherever F4SE drains them rather than wait for a frame that would never come.
    const bool startup = type == F4SE::MessagingInterface::kInputLoaded || type == F4SE::MessagingInterface::kGameDataReady;
    auto post = startup ? &Magelight::Game::AddStartupTask : &Magelight::Game::AddTask;
    if (!post([type, data, saveName] {
            if (GetCurrentThreadId() != s_mainThread)
                MgLog::error("Magelight: F4SE's task for message {} ran on thread {}, not the main thread", type,
                    GetCurrentThreadId());
            HandleF4SEMessage(type, data, saveName);
        })) {
        MgLog::error("Magelight: no F4SE task queue; message {} dropped", type);
    }
}

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
    // Init first: CommonLibF4's log_directory() names the folder from the save-folder name Init stores ("Fallout4");
    // before it the path is My Games\F4SE, the log cannot open and report_and_fail ends the game (Phase 1's first run).
    // false: CommonLib's own log setup would open Magelight.log under a second logger.
    F4SE::Init(a_f4se, false);
    s_mainThread = GetCurrentThreadId();
    Magelight::Game::SetTaskMainThread(s_mainThread);
    InitializeLogging();
    MgLog::info("{} v{} loading (built {} {})", PLUGIN_NAME, PLUGIN_VERSION, __DATE__, __TIME__);
    Magelight::Papyrus::Register();   // before the runtime check: scripts must always find their natives

    Magelight::InstallCrashTelemetry();
    Magelight::SysInfo::LogPlatform(std::format("Fallout 4 {} {}, F4SE {}", REL::Module::IsF4() ? "OG" : REL::Module::IsAE() ? "AE" : "NG",
        REL::Module::get().version().string("."), a_f4se->F4SEVersion().string(".")));

    // Load the Ultralight runtime DLLs from Data/F4SE/Plugins/Magelight/ NOW, before any delay-loaded import fires.
    // If the runtime is missing the plugin stays loaded but inert (logged), rather than taking F4SE down.
    if (!Magelight::PreloadRuntime()) {
        MgLog::error("Magelight: Ultralight runtime unusable (see above) — overlay disabled this session");
        return true;
    }

    if (const auto* messaging = F4SE::GetMessagingInterface()) {
        messaging->RegisterListener(OnF4SEMessage);
    }

    MgLog::info("Magelight: loaded; awaiting kGameDataReady to install the Present hook");
    return true;
}
