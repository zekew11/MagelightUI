#pragma once

// Fallout 4's input events live in fixed pools (30 ButtonEvents), read from AE 1.11.240 (docs/FO4_RESEARCH.md 0.3d).
// The adder (id 2268423) takes a slot never used yet, then, once all are used, the oldest event of its own type in the
// queue's list. It writes every field but the type, which only the pool's constructor sets. So an event taken out of a
// frame's input is only lent: typed kNone and never given its type back, or unlinked from the list, its slot is lost
// for good, and with all 30 lost no key or mouse button reaches the game again (the 2026-12-22 run, after some 30
// closed pages). An event is therefore marked, never unlinked, and gets its type back at the first batch that no
// longer holds it.
// The sticks' events have a pool of their own, of 6 (adder 2268427), which works the same way.
// Raw addresses, no engine headers; the caller guards the reads (SEH). One input dispatch at a time.

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace Magelight::EventPool
{
    inline constexpr std::size_t kType = 0x10, kNext = 0x18, kTime = 0x20;   // InputEvent
    inline constexpr std::uint32_t kNone = 7;                                 // INPUT_EVENT_TYPE::kNone: no handler acts on it

    inline std::uint32_t& U32(std::uintptr_t ev, std::size_t off) { return *reinterpret_cast<std::uint32_t*>(ev + off); }

    class Ledger
    {
    public:
        // Marks an event of the batch being dispatched as none. False when the ledger is full: the event is left as it is.
        bool Take(std::uintptr_t ev)
        {
            const std::uint32_t type = U32(ev, kType);
            if (type == kNone) return true;   // taken out already
            if (count_ == kCapacity) return false;
            lent_[count_++] = { ev, type };
            U32(ev, kType) = kNone;
            return true;
        }

        // At the start of a batch, `head` its first event (0: none). The queue's count (+0x20) only rises, so an event
        // from before the head has been through every receiver. One of the batch itself stays marked: the main menu
        // dispatches one batch twice (0.3b). Returns how many got their type back.
        int GiveBack(std::uintptr_t head)
        {
            int kept = 0, given = 0;
            for (int i = 0; i < count_; ++i) {
                const Lent l = lent_[i];
                if (head && static_cast<std::int32_t>(U32(l.ev, kTime) - U32(head, kTime)) >= 0) {
                    lent_[kept++] = l;
                    continue;
                }
                if (U32(l.ev, kType) == kNone) U32(l.ev, kType) = l.type;
                ++given;
            }
            count_ = kept;
            return given;
        }

        int Count() const { return count_; }

    private:
        static constexpr int kCapacity = 64;
        struct Lent { std::uintptr_t ev; std::uint32_t type; };
        Lent lent_[kCapacity]{};
        int count_ = 0;
    };

    // Which receiver's call the main input stage follows. PlayerControls gets input only once a world exists (0.3): at
    // the main menu of a fresh launch it is never called, and no hotkey or click reached the host (2026-12-27). While
    // the round before had no PlayerControls call, the stage runs after MenuControls. Once a round, never twice.
    class MainStageRound
    {
    public:
        bool AfterMenuControls()
        {
            done_ = !playerRan_;
            playerRan_ = false;
            return done_;
        }

        bool AfterPlayerControls()
        {
            playerRan_ = true;
            const bool run = !done_;
            done_ = false;
            return run;
        }

    private:
        bool playerRan_ = false, done_ = false;
    };

    // Which receiver's call the pad stage runs ahead of: the first one after the devices were polled. In every frame
    // the engine polls, then walks PlayerControls, then later MenuControls (0.3f), but at a fresh launch's main menu
    // PlayerControls is not called. Ahead of MenuControls alone, the game acted on every trigger and button a page
    // held (2026-12-30). With no poll ever counted (its hook failed) the stage runs ahead of MenuControls.
    class PadStageRound
    {
    public:
        void Polled() { polls_.fetch_add(1); }

        bool BeforePlayerControls() { return Take(); }
        bool BeforeMenuControls() { return polls_.load() == 0 || Take(); }

        // Each event goes through the stage once: a receiver's batch starts where its own last one ended, so the two
        // can overlap, and the main menu dispatches one batch twice (0.3b). `time` is the queue's count.
        bool Fresh(std::uint32_t time)
        {
            if (any_ && last_ - time < kBatch) return false;
            any_ = true;
            last_ = time;
            return true;
        }

    private:
        bool Take()
        {
            const std::uint32_t now = polls_.load();
            if (now == taken_) return false;
            taken_ = now;
            return true;
        }

        static constexpr std::uint32_t kBatch = 256;   // as PressOnce's
        std::atomic<std::uint32_t> polls_{ 0 };
        std::uint32_t taken_ = 0, last_ = 0;           // the input dispatch, one at a time
        bool any_ = false;
    };

    // The main menu dispatches one batch twice (0.3b), so a press left in it comes again: the toggle key would open the
    // mod list and close it. `time` is the event's place in the queue's count, which only rises.
    class PressOnce
    {
    public:
        bool Repeated(std::uint32_t time)
        {
            if (any_ && last_ - time < kBatch) return true;
            any_ = true;
            last_ = time;
            return false;
        }

    private:
        static constexpr std::uint32_t kBatch = 256;   // further back is a count that began again, not this batch
        std::uint32_t last_ = 0;
        bool any_ = false;
    };
}
