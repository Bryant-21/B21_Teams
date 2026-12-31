#pragma once

namespace b21teams::interjections {
void Install();
void Reset();
void NotifySpeech(const RE::TESTopicInfoEvent& event);
}
