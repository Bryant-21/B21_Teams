#pragma once

namespace b21teams::interjections {
enum class Step { Wait, Speak, Discard };

struct Timing {
    float elapsed{}, quiet{};

    Step Advance(float delta, bool waitingForEnd, bool talking)
    {
        elapsed += delta;
        if (elapsed >= 15.0F) return Step::Discard;
        // End events can precede the last audible words. An actor can also reject a line entirely.
        if (talking || (waitingForEnd && elapsed < 2.0F)) {
            quiet = 0;
            return Step::Wait;
        }
        quiet += delta;
        return quiet >= 0.4F ? Step::Speak : Step::Wait;
    }
};
}
