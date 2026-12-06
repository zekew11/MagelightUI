// The Papyrus tier on Fallout 4 (MagelightPapyrus.h; MagelightPapyrus.cpp is Skyrim's, kept unbuilt for upstream
// merges). Phase 7 binds papyrus/Magelight.psc's natives through F4SE's Papyrus interface
// (IVirtualMachine::BindNativeMethod with a std::monostate first argument, docs/FO4_RESEARCH.md 0.7) and replaces
// the ModEvents, which Fallout 4's Papyrus lacks. Until then no native is bound and scripts calling one fail.

#include "MagelightPapyrus.h"

namespace Magelight::Papyrus
{
    void Register()
    {
        MgLog::info("Magelight: Papyrus natives not bound on Fallout 4 yet (Phase 7)");
    }
}
