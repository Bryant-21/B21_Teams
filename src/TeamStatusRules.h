#pragma once

#include <cstdint>

namespace b21teams::teamstatus {
// The values are FUSIONHUD_TeamRow::status.
enum class Status : std::int32_t { Following, Downed, Attacking, Driving, WillDrive, Riding, Holding, Busy };

struct Facts {
    bool downed{}, inCombat{};
    int drive{};  // CompanionTeam DriveState: 0 none, 1 told to drive, 2 at the wheel
    bool riding{}, holding{}, busy{};
};

// Following draws nothing: it is what most rows are most of the time.
constexpr Status Pick(const Facts& f)
{
    if (f.downed) return Status::Downed;
    if (f.inCombat) return Status::Attacking;
    if (f.drive == 2) return Status::Driving;
    if (f.riding) return Status::Riding;
    if (f.drive == 1) return Status::WillDrive;
    if (f.holding) return Status::Holding;
    if (f.busy) return Status::Busy;
    return Status::Following;
}

// A new status shows once it has lasted kSettle seconds, so combat ending for a moment or a sit lasting one sample doesn't
// blink. Going down shows at once.
inline constexpr double kSettle = 1.0;
struct Steady {
    Status shown{}, pending{};
    double since{};
};
constexpr Status Settle(Steady& s, Status now, double seconds)
{
    if (now != s.pending) {
        s.pending = now;
        s.since = seconds;
    }
    if (now == Status::Downed || seconds - s.since >= kSettle) s.shown = now;
    return s.shown;
}
}
