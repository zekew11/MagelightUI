// src/EventPoolCore.h on a model of Fallout 4's button-event pool and queue, written from the game's own code (AE
// 1.11.240: the constructor 2268399, the adder 2268423, the append 2268431, the readers' walk at +0x1673AE0). The two
// controls take events out the old way (typed none for good; unlinked) and must run the pool dry.
// Exit 0 when every check passes.
#include "EventPoolCore.h"

#include <cstdio>
#include <cstring>

namespace P = Magelight::EventPool;

namespace
{
    int g_fails = 0;

    void Check(bool ok, const char* what)
    {
        std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
        if (!ok) ++g_fails;
    }

    constexpr int kPool = 30, kStickPool = 6;
    constexpr std::uint32_t kButton = 0, kStick = 4, kFree = 0xFFFFFFFF;

    struct Event   // 0x40 bytes, the game's layout
    {
        std::uint64_t vtable;
        std::uint32_t device, deviceId, type, pad;
        Event* next;
        std::uint32_t time, handled;
        std::uint64_t userEvent;
        std::uint32_t id, disabled;
        float value, held;
    };
    static_assert(sizeof(Event) == 0x40 && offsetof(Event, type) == P::kType && offsetof(Event, next) == P::kNext &&
                  offsetof(Event, time) == P::kTime);

    std::uintptr_t At(const Event* e) { return reinterpret_cast<std::uintptr_t>(e); }

    struct Queue
    {
        Event pool[kPool]{};
        int slots = kPool;              // the sticks' pool is this one with 6 slots and its own type (adder 2268427)
        std::uint32_t kind = kButton;
        Event* front = nullptr;
        Event* back = nullptr;
        std::uint32_t count = 0;
        std::uint32_t read = 0;   // the dispatcher's place

        explicit Queue(int n = kPool, std::uint32_t type = kButton) : slots(n), kind(type)
        {
            for (auto& e : pool) { e.time = kFree; e.type = type; }   // the only write of the type
        }

        void Add(std::uint32_t id, float value, float held)
        {
            Event* e = &pool[0];
            for (int i = 1; e->time != kFree && i < slots; ++i) e = &pool[i];
            if (e->time != kFree) {   // e is the last slot now, which the game goes on with when nothing is found
                Event *found = front, *prev = nullptr;
                while (found && (found->type != kind || found->time == kFree)) { prev = found; found = found->next; }
                if (found) {
                    if (prev) prev->next = found->next;
                    if (found == front) front = found->next;
                    if (found == back) back = prev;
                    found->time = kFree;
                    found->next = nullptr;
                    e = found;
                }
            }
            e->id = id;
            e->value = value;
            e->held = held;
            if (!front) front = e;
            if (back) back->next = e;
            back = e;
            e->time = count++;
            e->next = nullptr;
        }

        // The batch: the first event not read yet. The walk is bounded, as a list the controls broke may loop.
        Event* Head()
        {
            Event* e = front;
            for (int i = 0; e && e->time < read && i < 1000; ++i) e = e->next;
            read = count;
            return e;
        }
    };

    enum class How { Ledger, NoneForGood, Unlink };

    struct Game
    {
        Queue q;
        P::Ledger ledger;
        How how = How::Ledger;

        // One batch. Takes out the keys `swallow` names, and returns how many button events the game then acts on.
        int Frame(std::uint32_t swallow, int rounds = 1)
        {
            Event* head = q.Head();
            int acted = 0;
            for (int r = 0; r < rounds; ++r) {
                ledger.GiveBack(At(head));
                Event* prev = nullptr;
                for (Event *e = head, *next; e; e = next) {
                    next = e->next;
                    if (e->type == q.kind && e->id == swallow) {
                        if (how == How::Ledger) ledger.Take(At(e));
                        else {
                            e->type = P::kNone;
                            if (how == How::Unlink && prev) { prev->next = next; continue; }
                        }
                    }
                    prev = e;
                }
                for (Event* e = head; e; e = e->next) acted += e->type == q.kind;
            }
            return acted;
        }

        int LiveSlots() const
        {
            int n = 0;
            for (int i = 0; i < q.slots; ++i) n += q.pool[i].type == q.kind;
            return n;
        }
    };

    constexpr std::uint32_t kEscape = 0x1B, kW = 0x57, kShift = 0x10;

    // A page takes the left stick for some frames and closes: does a stick reach the game after?
    bool StickWorksAfter(How how, int frames)
    {
        constexpr std::uint32_t kLeft = 0xB, kRight = 0xC;
        Game g;
        g.q = Queue(kStickPool, kStick);
        g.how = how;
        for (int i = 0; i < frames; ++i) {
            g.q.Add(kLeft, 0.5f, 0.5f);
            if (g.Frame(kLeft) != 0) return false;
        }
        g.q.Add(kRight, 0.5f, 0.5f);
        return g.Frame(kLeft) == 1;
    }

    // Pages closed until W alone no longer reaches the game: the close's own key comes out as a press, then a release.
    int ClosesUntilDead(How how, int most)
    {
        Game g;
        g.how = how;
        for (int i = 1; i <= most; ++i) {
            if (how == How::Unlink) g.q.Add(kW, 1, 1);   // a held key ahead of it, so the taken one is not the head
            g.q.Add(kEscape, 1, 0);
            g.Frame(kEscape);
            g.q.Add(kEscape, 0, 0.1f);
            g.Frame(kEscape);
            g.q.Add(kW, 1, 0);
            if (g.Frame(0) != 1) return i;
        }
        return 0;
    }
}

int main()
{
    const int none = ClosesUntilDead(How::NoneForGood, 1000);
    std::printf("      control: typed none for good, W is dead after %d closes\n", none);
    Check(none > 0 && none <= kPool, "control: events typed none for good run the pool dry");
    const int unlinked = ClosesUntilDead(How::Unlink, 1000);
    std::printf("      control: unlinked, W is dead after %d closes\n", unlinked);
    Check(unlinked > 0 && unlinked <= kPool, "control: unlinked events break the queue");
    Check(ClosesUntilDead(How::Ledger, 10000) == 0, "10000 closes: W still reaches the game");

    Check(!StickWorksAfter(How::NoneForGood, kStickPool), "control: 6 frames of a stick typed none for good and no stick works");
    Check(StickWorksAfter(How::Ledger, 10000), "a page holding a stick for 10000 frames: the sticks work after");

    {
        Game g;
        g.q.Add(kEscape, 1, 0);
        Check(g.Frame(kEscape) == 0, "the taken event reaches no handler");
        Check(g.LiveSlots() == kPool - 1, "its slot is lent while its batch may still be read");
        Check(g.Frame(0) == 0 && g.LiveSlots() == kPool, "an empty batch gives it back");
    }
    {
        Game g;
        for (int i = 0; i < 40; ++i) { g.q.Add(kW, 1, 1); g.Frame(0); }   // the pool has gone round
        g.q.Add(kW, 1, 1);
        g.q.Add(kEscape, 1, 0);
        g.q.Add(kShift, 1, 0);
        Check(g.Frame(kEscape) == 2, "taken from the middle: the events around it are read");
        g.q.Add(kW, 1, 1);
        g.q.Add(kShift, 1, 1);
        Check(g.Frame(0) == 2 && g.LiveSlots() == kPool, "and the next batch is whole");
    }
    {
        Game g;
        g.q.Add(kEscape, 1, 0);
        Check(g.Frame(kEscape, 2) == 0, "a batch dispatched twice (the main menu): taken out both times");
        g.q.Add(kW, 1, 0);
        Check(g.Frame(0) == 1 && g.LiveSlots() == kPool, "and given back after");
    }
    {
        Game g;   // a taken key held for many frames
        bool ok = true;
        for (int i = 0; i < 500; ++i) {
            g.q.Add(kEscape, 1, i * 0.016f);
            g.q.Add(kW, 1, 1);
            ok = ok && g.Frame(kEscape) == 1 && g.ledger.Count() == 1;
        }
        Check(ok, "a key taken for 500 frames: one slot lent at a time, W read in each");
    }
    {
        Event a{}, b{};   // GiveBack's compare only
        a.time = 0xFFFFFFFE;
        b.time = 1;
        P::Ledger l;
        l.Take(At(&a));
        Check(l.GiveBack(At(&b)) == 1 && a.type == kButton, "the count wrapping round still reads as later");
        a.type = 1;
        l.Take(At(&a));
        l.Take(At(&a));
        Check(l.Count() == 1 && l.GiveBack(0) == 1 && a.type == 1, "a mouse move gets its own type back; taken twice is once");
    }
    {
        P::MainStageRound r;
        bool ok = true;
        for (int i = 0; i < 5; ++i) ok = ok && r.AfterMenuControls();
        Check(ok, "no world: the main stage runs after MenuControls in every round");
        Check(r.AfterMenuControls() && !r.AfterPlayerControls(), "the round the world appears in: once, not twice");
        for (int i = 0; i < 5; ++i) ok = ok && !r.AfterMenuControls() && r.AfterPlayerControls();
        Check(ok, "in game: after PlayerControls, once a round");
        Check(r.AfterPlayerControls() && !r.AfterMenuControls() && r.AfterPlayerControls(),
              "PlayerControls ahead of MenuControls for a round: still each one's own");
        r.AfterMenuControls();
        Check(r.AfterMenuControls(), "PlayerControls stops: MenuControls takes over a round later");
    }
    {
        P::PadStageRound r;
        Check(r.BeforeMenuControls() && r.BeforeMenuControls() && !r.BeforePlayerControls(),
              "no poll counted (its hook failed): the pad stage runs ahead of MenuControls");
        bool ok = true;
        for (int i = 0; i < 5; ++i) { r.Polled(); ok = ok && r.BeforePlayerControls() && !r.BeforeMenuControls(); }
        Check(ok, "in game: ahead of PlayerControls, once a poll");
        for (int i = 0; i < 5; ++i) { r.Polled(); ok = ok && r.BeforeMenuControls() && !r.BeforeMenuControls(); }
        Check(ok, "no world: ahead of MenuControls, once though it is called twice");
        r.Polled();
        ok = r.BeforeMenuControls();
        r.Polled();
        Check(ok && r.BeforePlayerControls() && !r.BeforeMenuControls(), "MenuControls first for a round: still ahead of both");
        Check(r.Fresh(0) && r.Fresh(1) && !r.Fresh(0) && !r.Fresh(1) && r.Fresh(2), "an event in both receivers' batches: once");
        P::PadStageRound w;
        Check(w.Fresh(0xFFFFFFFF) && w.Fresh(0) && !w.Fresh(0xFFFFFFFF), "the count wrapping round, once each");
    }
    {   // The 2026-12-30 bug: the button a page holds, as PlayerControls reads it in the frame's own order.
        auto playerSees = [](bool oldWay) {
            Event e{};
            e.type = kButton;
            P::PadStageRound r;
            P::Ledger l;
            r.Polled();
            if (!oldWay && r.BeforePlayerControls()) l.Take(At(&e));
            const bool seen = e.type == kButton;
            if (r.BeforeMenuControls()) l.Take(At(&e));
            return seen;
        };
        Check(playerSees(true), "control: ahead of MenuControls alone, the game reads the page's button");
        Check(!playerSees(false), "ahead of the first receiver, it does not");
    }
    {
        P::PressOnce p;
        Check(!p.Repeated(0) && p.Repeated(0), "the first press of all counts, its second dispatch does not");
        Check(!p.Repeated(5) && !p.Repeated(6) && p.Repeated(5) && p.Repeated(6), "two presses in a batch dispatched twice");
        Check(!p.Repeated(7), "the next press counts");
        P::PressOnce w;
        Check(!w.Repeated(0xFFFFFFFE) && !w.Repeated(1) && w.Repeated(0xFFFFFFFE), "the count wrapping round");
        P::PressOnce z;
        Check(!z.Repeated(100000) && !z.Repeated(3) && z.Repeated(3), "a count that began again blocks no press");
    }
    std::printf("%s\n", g_fails ? "FAILED" : "all passed");
    return g_fails ? 1 : 0;
}
