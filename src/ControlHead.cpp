#include "pch.h"
#include "ControlHead.h"

#include <algorithm>
#include <array>

namespace b21teams::control {
namespace {
using Slot = RE::BIPED_OBJECT;
constexpr std::array slots{Slot::kHairTop, Slot::kHairLong, Slot::kFaceGenHead, Slot::kHeadband,
    Slot::kEyes, Slot::kBeard, Slot::kMouth, Slot::kScalp};

struct Part {
    RE::NiPointer<RE::NiAVObject> node;
    bool culled{};

    void Restore()
    {
        if (node && node->GetAppCulled() != culled) node->SetAppCulled(culled);
        node.reset();
    }
};
std::array<Part, slots.size() + 1> hidden;
}

void RestoreHead()
{
    for (auto& part : hidden) part.Restore();
}

void HideHead(RE::Actor& actor)
{
    std::array<RE::NiAVObject*, slots.size() + 1> current{};
    if (auto* root = actor.Get3D()) {
        auto* face = actor.GetFaceNodeSkinned();
        if (face != root) current.back() = face;
        const auto& biped = actor.GetBiped(false);
        if (biped && (face || (actor.race && actor.race->data.bodyObject == Slot::kBody))) {
            auto* body = biped->GetBipObject(Slot::kBody)->partClone.get();
            for (std::size_t i = 0; i < slots.size(); ++i) {
                const auto* object = biped->GetBipObject(slots[i]);
                auto* node = object->partClone.get();
                if (!node || node == root || node == biped->GetRoot() || node == body) continue;
                if (object->armorAddon && (object->armorAddon->bipedModelData.bipedObjectSlots & 0xFFF8u)) continue;
                if (!std::ranges::contains(current, node)) current[i] = node;
            }
        }
    }
    // A rebuilt head or changed outfit can move the same clone between slots.
    for (std::size_t i = 0; i < hidden.size(); ++i)
        if (hidden[i].node.get() != current[i]) hidden[i].Restore();
    for (std::size_t i = 0; i < hidden.size(); ++i) {
        auto* node = current[i];
        if (!node) continue;
        auto& part = hidden[i];
        if (!part.node) {
            part.node.reset(node);
            part.culled = node->GetAppCulled();
        }
        if (!node->GetAppCulled()) node->SetAppCulled(true);
    }
}
}
