// Magelight UI — F4SE plugin entry (Fallout 4 AE; main.cpp is the Skyrim one, kept unbuilt for upstream merges).
//
// Load order of operations, as on Skyrim: logging first, Papyrus natives registered unconditionally (scripts must find
// them even when the runtime is missing), crash telemetry armed, the platform logged, the Ultralight runtime preloaded
// (inert-not-crashy when absent), then the messaging listener: the input sink at the earliest device-manager moment,
// the graphics adapters and the Present hook once the game data is ready, UI mode force-exited at every load
// boundary, world-ready + the version gate at kPostLoadGame / kNewGame. The host itself is Magelight.cpp; the exported
// API tables are MagelightApiExport.cpp. Phase 1: the seam (GameFO4.cpp) installs no hook yet, so the plugin is inert.

#include <F4SE/F4SE.h>
#include <REL/REL.h>
#include <spdlog/sinks/base_sink.h>

#include <share.h>

#include <cstdio>
#include <filesystem>
#include <format>
#include <mutex>
#include <stdexcept>

#include "Magelight.h"
#include "MagelightGameTask.h"
#include "MagelightPapyrus.h"
#include "MagelightSysInfo.h"

// The plugin record F4SE reads before loading (the NG-style F4SEPlugin_Version). The version derives from CMake
// (PLUGIN_VERSION_MAJOR/MINOR/PATCH), the single source of truth. Address-library ids only: AE 1.11.240 is the
// runtime this build is checked on (D1); others join as Phase 10b checks them.
F4SE_EXPORT constinit auto F4SEPlugin_Version = []() noexcept {
    F4SE::PluginVersionData data{};
    data.PluginVersion({ PLUGIN_VERSION_MAJOR, PLUGIN_VERSION_MINOR, PLUGIN_VERSION_PATCH, 0 });
    data.PluginName("Magelight");
    data.AuthorName("Severause");
    data.UsesAddressLibrary(true);
    data.UsesSigScanning(false);
    data.IsLayoutDependent(true);
    data.HasNoStructUse(false);
    data.CompatibleVersions({ F4SE::RUNTIME_1_11_240 });
    return data;
}();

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

static void OnF4SEMessage(F4SE::MessagingInterface::Message* msg)
{
    if (!msg) return;
    // The main thread, mid-load: a load-boundary exit's posts go through the pump (MagelightGameTask.h).
    Magelight::GameTask::Scope pumpScope;
    switch (msg->type) {
    case F4SE::MessagingInterface::kInputLoaded:
        // Earliest moment the device manager exists — see RegisterInputSink.
        Magelight::RegisterInputSink();
        break;
    case F4SE::MessagingInterface::kGameDataReady:
        // F4SE's kDataLoaded. It carries a bool: true once the data is loaded (false when it is about to reload).
        if (!msg->data) break;
        Magelight::SysInfo::LogGraphicsAdapters();
        Magelight::DetectImeHosts();
        Magelight::InstallHook();
        Magelight::RegisterInputSink();
        break;
    case F4SE::MessagingInterface::kPreLoadGame:
        // Never carry UI mode (suspended controls, cursor menu) across a load.
        Magelight::ForceExitUIMode();
        break;
    case F4SE::MessagingInterface::kPostLoadGame:
    case F4SE::MessagingInterface::kNewGame:
        Magelight::ForceExitUIMode();
        Magelight::NotifyWorldReady();
        Magelight::ShowVersionGateIfNeeded();
        break;
    default:
        break;
    }
}

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
    // Init first: CommonLibF4's log_directory() names the folder from the save-folder name Init stores ("Fallout4");
    // before it the path is My Games\F4SE, the log cannot open and report_and_fail ends the game (Phase 1's first run).
    // false: CommonLib's own log setup would open Magelight.log under a second logger.
    F4SE::Init(a_f4se, false);
    InitializeLogging();
    MgLog::info("{} v{} loading (built {} {})", PLUGIN_NAME, PLUGIN_VERSION, __DATE__, __TIME__);
    Magelight::Papyrus::Register();   // before the runtime check: scripts must always find their natives

    Magelight::InstallCrashTelemetry();
    Magelight::SysInfo::LogPlatform(std::format("Fallout 4 {} {}, F4SE {}", REL::Module::IsAE() ? "AE" : "NG",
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
