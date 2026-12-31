#pragma once

namespace RE {
class Actor;
class BGSScene;
class PlayerCharacter;
class TESTopic;
}

namespace b21teams::interjections {
void InstallSource();
void ResetSource();
void PollSource(RE::PlayerCharacter& player);
void QueueTopic(RE::TESTopic& topic, RE::BGSScene* scene, RE::Actor* speaker);
}
