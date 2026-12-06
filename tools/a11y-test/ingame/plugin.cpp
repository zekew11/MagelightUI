// MgA11yTest: the accessibility channel (1.10.0) in game. It registers an accessibility listener, as an assistive
// plugin would, and writes every message it hears to the extender's MgA11yTest.log (in its F4SE or SKSE log folder)
// with the view, its mod and view name, and the view holding UI mode (GetUIModeView). Nothing is spoken. Never shipped
// to players.

#include "../../ingame/MgTestPlugin.h"   // before the Magelight header: CommonLib includes <windows.h>

#include "MagelightUI_Mod.h"

#include <string>

namespace {
    namespace ML = MAGELIGHT_API;

    ML::MagelightMod g_mod;

    // Render thread: no game state, nothing that blocks.
    void OnMessage(ML::ViewId view, const char* json, void*)
    {
        std::string who = "?";
        ML::ViewDesc d{};
        d.size = sizeof(d);
        if (g_mod.v4()->GetViewInfo(view, &d) == ML::Result::Ok && d.name) who = d.name;
        MgTest::log::info("[MgA11yTest] view {} ({}) ui={} {}", view, who, g_mod.uiModeView(), json ? json : "");
    }

    void OnDataLoaded()
    {
        if (!g_mod.acquire("MgA11yTest", "Accessibility test", 1, 10, 0, ML::CallbackThread::RenderThread)) {
            MgTest::log::error("[MgA11yTest] Magelight UI 1.10.0+ not present");
            return;
        }
        auto* api = g_mod.v4();
        MgTest::log::info("[MgA11yTest] QueryCapability a11y={} uiModeView={}", api->QueryCapability("a11y"),
                        api->QueryCapability("uiModeView"));
        MgTest::log::info("[MgA11yTest] listener {}",
                        g_mod.setAccessibilityListener(&OnMessage, nullptr) ? "registered" : "REFUSED");
    }
}

MG_TEST_PLUGIN("MgA11yTest", OnDataLoaded)
