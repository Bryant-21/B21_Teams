#pragma once

namespace b21teams::interjections {
bool CompanionTopic(RE::TESTopic& topic);
RE::TESTopicInfo* PickLine(RE::TESTopic& topic, RE::Actor& member, RE::PlayerCharacter& player);
}
