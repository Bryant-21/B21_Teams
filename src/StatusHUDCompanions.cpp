#include "pch.h"
#include "StatusHUDCompanions.h"
#include "CompanionIcons.h"
#include "Api.h"
#include "TeamRoster.h"
#include "CompanionTeam.h"
#include "Revive.h"
#include "fusionframework/ItemRender.h"
#include "fusionframework/ModelPreviewRules.h"
#include "PerkShare.h"
#include "GameIDs.h"
#include "PortraitCloneRules.h"
#include "TeamStatusRules.h"
#include <RE/B/BSGraphics.h>
#include <RE/B/BSShaderProperty.h>
#include <RE/B/BGSBodyPart.h>
#include <RE/B/BSFlattenedBoneTree.h>
#include <RE/B/BSSkinInstance.h>
#include <RE/I/Interface3D.h>
#include <RE/N/NiCamera.h>
#include <RE/N/NiCloningProcess.h>
#include <RE/N/NiUpdateData.h>
#include <RE/N/NiTexture.h>
#include <d3d11.h>
#include "fusionframework/Hooks.h"
#include <chrono>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <unordered_set>

namespace b21teams::statushud::companions {
namespace {
using Clock = std::chrono::steady_clock;
using Renderer = RE::Interface3D::Renderer;
using Pixels = std::array<unsigned char, 128 * 128 * 4>;
static_assert(portraitstyle::kSide == kPortraitSide && icons::kSide == kPortraitSide);
struct Portrait {
    std::uint64_t appearance{};
    portraitstyle::Settled settled;
    RE::NiPointer<RE::NiAVObject> model;
    RE::NiPoint3 focus;
    float radius{};
    Clock::time_point retry{};
    // The styled picture the native HUD shows; a new one gets a new revision.
    std::shared_ptr<const Pixels> styled;
    std::uint64_t revision{};
    // The unstyled capture, so a style or shape change restyles it without drawing the model again.
    std::unique_ptr<Pixels> capture;
    // The icon standing in for the rendered portrait (icons::For), null while the model is drawn.
    std::shared_ptr<const Pixels> icon;
    portraitstyle::Look look;
    portraitstyle::Framing framing{};
    bool facing{};
};
struct Member {
    std::uint32_t id;
    std::string name, shared;
    float health, rads;
    bool downed, leader;
    int level;
    bool levelUp;
    bool speaking;
    int drive;
    int status;
    float ap{-1};
    int stimpaks{-1}, grenades{-1};
};
std::mutex mutex;
std::vector<Member> members;
// Each member's held weapon seen from the side, on the list grid; only for our own rows.
std::map<std::uint32_t, std::shared_ptr<const fusionframework::icons::Icon>> weapons;
std::map<std::uint32_t, Portrait> portraits;
std::map<std::uint32_t, teamstatus::Steady> statuses;
std::vector<Portrait> retired;
Renderer* renderer{};
std::uint64_t sequence{};
bool showPortraits{};
portraitstyle::Look look;
portraitstyle::Framing framing{};
bool faceCamera{};

// Rows another mod adds for what follows the player but is no actor (api setGuest), after the members'.
struct Guest {
    std::string name;
    float health{};
    std::shared_ptr<const Pixels> picture;
};
std::mutex guestMutex;
std::map<std::uint32_t, Guest> guests;


// Forms and item mods only: the actor's 3D and biped objects are new after every fast travel or cell change, and a picture
// taken while they load comes out washed out.
std::uint64_t Appearance(RE::Actor& actor)
{
    constexpr std::uint64_t seed = 14695981039346656037ULL;
    const auto mix = [](std::uint64_t value, const void* data, std::size_t bytes) {
        const auto* first = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < bytes; ++i) value = (value ^ first[i]) * 1099511628211ULL;
        return value;
    };
    auto hash = seed;
    const auto add = [&](const void* data, std::size_t bytes) { hash = mix(hash, data, bytes); };
    add(&actor.race, sizeof(actor.race));
    // Summed, so the inventory's order does not matter.
    std::uint64_t worn = 0;
    if (auto* inventory = actor.inventoryList) {
        RE::BSAutoReadLock read{inventory->rwLock};
        for (const auto& item : inventory->data) {
            if (!item.object || !item.object->Is(RE::ENUM_FORM_ID::kARMO)) continue;
            for (const auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                if (!stack->IsEquipped()) continue;
                auto piece = mix(seed, &item.object, sizeof(item.object));
                const auto* instance = stack->extra ? stack->extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr;
                if (instance && instance->values)
                    for (const auto& mod : instance->GetIndexData()) piece = mix(piece, &mod.objectID, sizeof(mod.objectID));
                worn += piece;
            }
        }
    }
    add(&worn, sizeof(worn));
    if (const auto* npc = actor.GetNPC()) {
        add(&npc->originalRace, sizeof(npc->originalRace));
        add(&npc->morphWeight, sizeof(npc->morphWeight));
        add(&npc->tintingData, sizeof(npc->tintingData));
        add(&npc->bodyTintColorR, sizeof(npc->bodyTintColorR));
        add(&npc->bodyTintColorG, sizeof(npc->bodyTintColorG));
        add(&npc->bodyTintColorB, sizeof(npc->bodyTintColorB));
        add(&npc->bodyTintColorA, sizeof(npc->bodyTintColorA));
        if (npc->headRelatedData) {
            add(&npc->headRelatedData->hairColor, sizeof(npc->headRelatedData->hairColor));
            add(&npc->headRelatedData->facialHairColor, sizeof(npc->headRelatedData->facialHairColor));
            add(&npc->headRelatedData->faceDetails, sizeof(npc->headRelatedData->faceDetails));
        }
        if (npc->tintingData)
            for (auto* entry : npc->tintingData->entriesA) {
                if (!entry) continue;
                add(&entry->idLink, sizeof(entry->idLink));
                add(&entry->tintingValue, sizeof(entry->tintingValue));
                if (entry->GetType() == RE::BGSCharacterTint::EntryType::kPalette) {
                    const auto* palette = static_cast<const RE::BGSCharacterTint::PaletteEntry*>(entry);
                    add(&palette->tintingColor, sizeof(palette->tintingColor));
                    add(&palette->swatchID, sizeof(palette->swatchID));
                }
            }
        if (npc->headParts && npc->numHeadParts > 0)
            add(npc->headParts, std::size_t(npc->numHeadParts) * sizeof(RE::BGSHeadPart*));
        if (npc->morphRegionSliderValues)
            for (float value : *npc->morphRegionSliderValues) add(&value, sizeof(value));
        if (npc->morphSliderValues)
            for (const auto& [key, value] : *npc->morphSliderValues) {
                add(&key, sizeof(key));
                add(&value, sizeof(value));
            }
        if (npc->facialBoneRegionSliderValues)
            for (const auto& [key, value] : *npc->facialBoneRegionSliderValues) {
                add(&key, sizeof(key));
                add(&value, sizeof(value));
            }
    }
    return hash;
}

void Freeze(RE::NiAVObject& object)
{
    object.controllers.reset();
    object.collisionObject.reset();
    object.userData = 0;
    object.fadeAmount = 1;
    // A cloned fade node starts fully faded out (BSFadeNode::Init) and only the world's fade
    // manager raises it, so the offscreen draw showed nothing. Same writes as TurnFadeNodeOn
    // and SetIgnoreFade(true); offsets and bits match OG and AE.
    if (auto* fade = object.IsFadeNode()) {
        fade->currentFade = fade->currentDecalFade = fade->previousMaxA = 1;
        fade->flags.flags |= 0x8000 | 0x2000000000;
    }
    if (auto* node = object.IsNode())
        for (auto& child : node->children) if (child) Freeze(*child);
}

// The forward draw (PostEffect::kNone) has no Face or SkinTint lighting shaders: retail ships them precompiled
// only for the deferred world path, BSShader::BeginTechnique finds no pixel shader and the pass is skipped, so
// Preston's face and rear head vanished. The default technique draws them from the baked FaceGen diffuse.
// GetRenderPasses_Forward keeps a property's passes until lastRenderPassState changes, so that is reset too.
// The clone owns its shader properties.
// In the deferred draw the Face technique speckled Preston's face, so `headsOnly` gives FaceGen heads the
// default technique there too. An NPC's baked FaceGen diffuse already carries its skin tone; body skin keeps
// SkinTint.
void UsePlainTechniques(RE::NiAVObject& object, bool headsOnly)
{
    if (auto* geometry = object.IsGeometry())
        if (auto* shader = static_cast<RE::BSShaderProperty*>(geometry->properties[1].get())) {
            constexpr std::uint64_t face = 1ULL << 10, skinTint = 1ULL << 21;
            const auto* rtti = shader->GetRTTI();
            auto& flags = reinterpret_cast<std::uint64_t&>(shader->flags);
            if (rtti && rtti->GetName() && std::string_view{rtti->GetName()} == "BSLightingShaderProperty" &&
                (flags & (headsOnly ? face : face | skinTint))) {
                flags &= ~(face | skinTint);
                shader->lastRenderPassState = 0x7FFFFFFF;
            }
        }
    if (auto* node = object.IsNode())
        for (auto& child : node->children) if (child) UsePlainTechniques(*child, headsOnly);
}

using Managers = portraitclone::Unlinked<RE::NiPointer<RE::NiTimeController>>;

// A behavior graph's Gamebryo sequence generator (the Assaultron's face plates) attaches an NiControllerManager to
// the live 3D at runtime. A clone's copies of its sequences still pointed at the live blend interpolators, and
// releasing them emptied those; the next animation update crashed (Adelaide). The managers are
// unlinked for the clone, which Freeze strips of controllers anyway. Capture runs as an F4SE task on the main thread.
void UnlinkManagers(RE::NiAVObject& object, Managers& managers)
{
    managers.From(object.controllers, [](RE::NiTimeController& controller) {
        const auto* rtti = controller.GetRTTI();
        return rtti && rtti->GetName() && std::string_view{rtti->GetName()} == "NiControllerManager";
    });
    if (auto* node = object.IsNode())
        for (auto& child : node->children) if (child) UnlinkManagers(*child, managers);
}

// BSSkin::BoneData: each skinned bone's bound and inverse bind (skin space to bone space), in the skin's bone order.
struct SkinBone {
    RE::NiBound bound;
    RE::NiTransform inverseBind;
};
static_assert(sizeof(SkinBone) == 0x50);
struct SkinBoneData {
    void* vtable;
    std::uint64_t refCount;
    SkinBone* bones;
    std::uint32_t capacity, pad0, size, pad1;
};

portraitstyle::Rotation ToRotation(const RE::NiMatrix3& m)
{
    return {{{m[0][0], m[0][1], m[0][2]}, {m[1][0], m[1][1], m[1][2]}, {m[2][0], m[2][1], m[2][2]}}};
}

void Store(const portraitstyle::Rotation& rotation, RE::NiMatrix3& m)
{
    for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 3; ++c) m[r][c] = rotation[r][c];
}

template <class Visit>
void Walk(RE::NiAVObject& object, Visit&& visit)
{
    visit(object);
    if (auto* node = object.IsNode())
        for (auto& child : node->children) if (child) Walk(*child, visit);
}

// bCompanionPortraitFaceCamera. Most of an actor's bones are entries of a BSFlattenedBoneTree, which builds an
// entry's world from its local and its parent entry's world, or copies it from the entry's node (UpdateBoneArray):
// both locals are written. The bind pose comes from the skins, so any skinned race works; a bone no skin lists keeps
// its pose. Bone names are pooled BSFixedStrings, so their pointers compare.
void FaceCamera(RE::NiNode& root, RE::NiAVObject& head, const char* skull, RE::TESFormID id)
{
    using portraitstyle::Rotation;
    RE::BSFlattenedBoneTree* tree{};
    std::unordered_set<const RE::NiAVObject*> nodes;
    Walk(root, [&](RE::NiAVObject& object) {
        nodes.insert(&object);
        if (!tree) tree = netimmerse_cast<RE::BSFlattenedBoneTree*>(&object);
    });
    const int count = tree && tree->bone ? tree->boneCount : 0;
    const auto entryOf = [&](const void* world) {
        const auto offset = reinterpret_cast<std::intptr_t>(world) - reinterpret_cast<std::intptr_t>(count ? &tree->bone[0].world : nullptr);
        constexpr auto stride = static_cast<std::intptr_t>(sizeof(RE::BSFlattenedBoneTree::FlattenedBone));
        return count && offset >= 0 && offset % stride == 0 && offset / stride < count ? static_cast<int>(offset / stride) : -1;
    };
    std::map<const char*, Rotation> rest;
    Walk(root, [&](RE::NiAVObject& object) {
        auto* shape = object.IsGeometry();
        auto* skin = shape ? shape->skinInstance.get() : nullptr;
        const auto* data = skin ? reinterpret_cast<const SkinBoneData*>(skin->boneData.get()) : nullptr;
        if (!data || !data->bones || data->size != skin->bones.size() || skin->rawBones.size() != skin->bones.size()) return;
        for (std::uint32_t i = 0; i < data->size; ++i) {
            const char* name = nullptr;
            // A skin's bones are raw pointers that nothing clears: one outside the clone may be freed.
            if (const auto* bone = skin->bones[i]; nodes.contains(bone)) name = bone->name.c_str();
            else if (const int entry = entryOf(skin->rawBones[i]); entry >= 0) name = tree->bone[entry].name.c_str();
            if (name && *name)
                rest.try_emplace(name, portraitstyle::RestWorld(ToRotation(data->bones[i].inverseBind.rotate), ToRotation(shape->world.rotate)));
        }
    });
    struct Bone {
        int entry;
        RE::NiAVObject* node;
        const char* name;
    };
    const auto byName = [&](const char* name) {
        for (int i = 0; i < count; ++i)
            if (_stricmp(tree->bone[i].name.c_str(), name) == 0) return i;
        return -1;
    };
    const auto eye = [](const char* name) {
        const std::string_view text{name};
        return std::search(text.begin(), text.end(), "eye", "eye" + 3, [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == b;
        }) != text.end();
    };
    std::vector<Bone> bones;
    int at = byName(head.name.c_str());
    // A human's head part frames the Neck and names the skull bone as its target: the turn starts there.
    if (const int below = skull ? byName(skull) : -1; at >= 0 && below > at) {
        int up = below;
        while (up > at) up = tree->bone[up].parent;
        if (up == at) at = below;
    }
    if (at >= 0) {
        if (const int neck = tree->bone[at].parent; neck >= 0) bones.push_back({neck, tree->bone[neck].node.get(), tree->bone[neck].name.c_str()});
        bones.push_back({at, tree->bone[at].node.get(), tree->bone[at].name.c_str()});
        for (int i = at + 1; i < count; ++i) {
            if (!eye(tree->bone[i].name.c_str())) continue;
            int up = tree->bone[i].parent;
            while (up > at) up = tree->bone[up].parent;
            if (up == at) bones.push_back({i, tree->bone[i].node.get(), tree->bone[i].name.c_str()});
        }
    } else {
        if (head.parent) bones.push_back({-1, head.parent, head.parent->name.c_str()});
        bones.push_back({-1, &head, head.name.c_str()});
        Walk(head, [&](RE::NiAVObject& object) {
            if (&object != &head && !object.IsGeometry() && eye(object.name.c_str())) bones.push_back({-1, &object, object.name.c_str()});
        });
    }
    const auto world = [&](const Bone& bone) -> const RE::NiMatrix3& {
        return bone.node ? bone.node->world.rotate : tree->bone[bone.entry].world.rotate;
    };
    std::string report;
    for (const auto& bone : bones) {
        const auto found = rest.find(bone.name);
        if (found == rest.end()) continue;
        const auto now = ToRotation(world(bone));
        const auto wanted = portraitstyle::TurnToward(now, found->second, portraitstyle::kMostTurn);
        if (bone.entry >= 0) {
            const int parent = tree->bone[bone.entry].parent;
            Store(portraitstyle::LocalFor(wanted, ToRotation(parent >= 0 ? tree->bone[parent].world.rotate : tree->world.rotate)),
                tree->bone[bone.entry].local.rotate);
        }
        if (bone.node && bone.node->parent)
            Store(portraitstyle::LocalFor(wanted, ToRotation(bone.node->parent->world.rotate)), bone.node->local.rotate);
        RE::NiUpdateData update;
        root.Update(update);
        constexpr float degrees = 57.2958F;
        report += std::format(" {} {:.0f}", bone.name, portraitstyle::AngleBetween(now, wanted) * degrees);
        if (const float off = portraitstyle::AngleBetween(ToRotation(world(bone)), wanted); off > .05F)
            report += std::format(" (kept {:.0f} off)", off * degrees);
    }
    spdlog::info("companion HUD: {:08X} faces the camera, degrees turned:{}", id, report.empty() ? " none (no skinned head)" : report);
}

bool Capture(RE::Actor& actor, RE::NiAVObject& source, Portrait& portrait)
{
    RE::NiCloningProcess cloning{};
    cloning.copyType = RE::NiCloningProcess::CopyType::kCopyExact;
    cloning.scale = {1, 1, 1};
    Managers managers;
    UnlinkManagers(source, managers);
    RE::NiPointer<RE::NiObject> clone{source.CreateClone(cloning)};
    source.ProcessClone(cloning);
    if (const auto missed = managers.Restore())
        spdlog::warn("companion HUD: {:08X}: {} controller manager(s) left off; their chain changed during the clone",
            actor.GetFormID(), missed);
    auto* root = clone ? clone->IsNode() : nullptr;
    if (!root) return false;
    Freeze(*root);
    root->SetAppCulled(false);
    root->local.rotate.MakeIdentity();
    root->local.translate = {0, 0, 0};
    root->local.scale = 1;
    RE::NiUpdateData update;
    root->Update(update);
    auto* head = static_cast<RE::NiAVObject*>(nullptr);
    const char* skull = nullptr;
    if (const auto* body = actor.GetBodyPartData()) {
        for (const auto part : {RE::BGSBodyPartData::Head1, RE::BGSBodyPartData::Head2,
            RE::BGSBodyPartData::FaceTargetSource, RE::BGSBodyPartData::Eye, RE::BGSBodyPartData::LookAt}) {
            const auto* data = body->partArray[part];
            if (!data) continue;
            if (data->nodeName.length()) head = root->GetObjectByName(data->nodeName);
            if (head && data->targetName.length()) skull = data->targetName.c_str();
            if (!head && data->targetName.length()) head = root->GetObjectByName(data->targetName);
            if (head) break;
        }
    }
    const auto bound = root->worldBound;
    // While the face editor rebuilds a head the bound is garbage (radius ~8e9); the capture is retried.
    if (!std::isfinite(bound.fRadius) || bound.fRadius <= 0 || bound.fRadius > 1000) return false;
    // A bone the update skipped keeps the live actor's world position; frame the bound instead.
    if (head && head->world.translate.GetDistance(bound.center) > bound.fRadius) head = nullptr;
    if (head && faceCamera) FaceCamera(*root, *head, skull, actor.GetFormID());
    const auto frame = portraitstyle::FrameFor(framing, head != nullptr, head ? head->worldBound.fRadius : 0,
        bound.fRadius);
    portrait.focus = (head ? head->world.translate : bound.center) + RE::NiPoint3{0, 0, frame.lift};
    portrait.radius = frame.radius;
    portrait.framing = framing;
    portrait.facing = faceCamera;
    portrait.model = root;
    return true;
}

// A mapped CPU copy of a render or depth target, released with the object.
class Readback
{
public:
    explicit Readback(void* target)
    {
        auto* graphics = RE::BSGraphics::GetRendererData();
        auto* source = reinterpret_cast<ID3D11Texture2D*>(target);
        if (!graphics || !graphics->device || !graphics->context || !source) return;
        context = reinterpret_cast<ID3D11DeviceContext*>(graphics->context);
        source->GetDesc(&description);
        if (!description.Width || !description.Height || description.SampleDesc.Count != 1) return;
        auto staged = description;
        staged.Usage = D3D11_USAGE_STAGING;
        staged.BindFlags = staged.MiscFlags = 0;
        staged.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(reinterpret_cast<ID3D11Device*>(graphics->device)->CreateTexture2D(&staged, nullptr, &staging))) return;
        context->CopyResource(staging, source);
        if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) mapped.pData = nullptr;
    }
    ~Readback()
    {
        if (mapped.pData) context->Unmap(staging, 0);
        if (staging) staging->Release();
    }
    Readback(const Readback&) = delete;
    Readback& operator=(const Readback&) = delete;
    explicit operator bool() const { return mapped.pData; }
    const unsigned char* At(unsigned x, unsigned y, unsigned bytes) const
    {
        return static_cast<const unsigned char*>(mapped.pData) + y * mapped.RowPitch + x * bytes;
    }
    D3D11_TEXTURE2D_DESC description{};

private:
    ID3D11DeviceContext* context{};
    ID3D11Texture2D* staging{};
    D3D11_MAPPED_SUBRESOURCE mapped{};
};

// Swizzle for a readable colour target: true for BGRA, false for RGBA, empty for any other format.
std::optional<bool> Bgra(const Readback& colour)
{
    switch (colour.description.Format) {
    case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return true;
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return false;
    default: return std::nullopt;
    }
}

bool ReadTarget(Pixels& pixels)
{
    auto* targets = RE::BSGraphics::RenderTargetManager::GetSingleton();
    if (!targets) return false;
    const Readback colour{targets->GetRenderTarget(63).texture};
    const auto bgra = colour ? Bgra(colour) : std::nullopt;
    if (!bgra) return false;
    constexpr unsigned size = 128;
    const auto side = std::min(colour.description.Width, colour.description.Height);
    const auto left = (colour.description.Width - side) / 2, top = (colour.description.Height - side) / 2;
    for (unsigned y = 0; y < size; ++y)
        for (unsigned x = 0; x < size; ++x) {
            const auto* sourcePixel = colour.At(left + x * side / size, top + y * side / size, 4);
            auto* pixel = &pixels[(y * size + x) * 4];
            for (unsigned c = 0; c < 4; ++c) pixel[c] = sourcePixel[*bgra && c < 3 ? 2 - c : c];
        }
    return true;
}

// The deferred composite paints its whole target, so its background cannot be matted out by colour. Every
// portrait surface, hair cards and lashes included, writes depth: a pixel still holding the depth cleared into
// the target's far corner is background. Each portrait pixel averages its block of the centre square, so edges
// keep partial cover. `exposure` is the covered pixels' brightness over their albedo (target 26), or 0 when the
// albedo is unreadable.
bool ReadDeferred(Pixels& pixels, float& exposure)
{
    auto* targets = RE::BSGraphics::RenderTargetManager::GetSingleton();
    if (!targets) return false;
    const Readback colour{targets->GetRenderTarget(63).texture}, depth{targets->GetDepthStencilTarget(1).texture};
    const auto bgra = colour ? Bgra(colour) : std::nullopt;
    if (!bgra || !depth || depth.description.Width != colour.description.Width ||
        depth.description.Height != colour.description.Height) return false;
    const Readback albedo{targets->GetRenderTarget(26).texture};
    const auto albedoBgra = albedo && albedo.description.Width == colour.description.Width &&
        albedo.description.Height == colour.description.Height ? Bgra(albedo) : std::nullopt;
    std::uint64_t lit = 0, unlit = 0;
    const auto [bytes, mask] = [&]() -> std::pair<unsigned, std::uint32_t> {
        switch (depth.description.Format) {
        case DXGI_FORMAT_R24G8_TYPELESS: case DXGI_FORMAT_D24_UNORM_S8_UINT: return {4, 0xFFFFFF};
        case DXGI_FORMAT_R32_TYPELESS: case DXGI_FORMAT_D32_FLOAT: return {4, 0xFFFFFFFF};
        case DXGI_FORMAT_R32G8X24_TYPELESS: case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return {8, 0xFFFFFFFF};
        case DXGI_FORMAT_R16_TYPELESS: case DXGI_FORMAT_D16_UNORM: return {2, 0xFFFF};
        default: return {0, 0};
        }
    }();
    if (!bytes) return false;
    const auto depthAt = [&](unsigned x, unsigned y) {
        std::uint32_t value{};
        std::memcpy(&value, depth.At(x, y, bytes), std::min(bytes, 4u));
        return value & mask;
    };
    const auto background = depthAt(0, 0);
    constexpr unsigned size = 128;
    const auto side = std::min(colour.description.Width, colour.description.Height);
    if (side < size) return false;
    const auto left = (colour.description.Width - side) / 2, top = (colour.description.Height - side) / 2;
    for (unsigned y = 0; y < size; ++y)
        for (unsigned x = 0; x < size; ++x) {
            unsigned total = 0, covered = 0;
            std::array<unsigned, 3> sum{};
            for (auto sy = top + y * side / size; sy < top + (y + 1) * side / size; ++sy)
                for (auto sx = left + x * side / size; sx < left + (x + 1) * side / size; ++sx) {
                    ++total;
                    if (depthAt(sx, sy) == background) continue;
                    ++covered;
                    const auto* sourcePixel = colour.At(sx, sy, 4);
                    for (unsigned c = 0; c < 3; ++c) sum[c] += sourcePixel[*bgra ? 2 - c : c];
                    if (albedoBgra) {
                        const auto* base = albedo.At(sx, sy, 4);
                        lit += sourcePixel[0] + sourcePixel[1] + sourcePixel[2];
                        unlit += base[0] + base[1] + base[2];
                    }
                }
            auto* pixel = &pixels[(y * size + x) * 4];
            for (unsigned c = 0; c < 3; ++c) pixel[c] = static_cast<unsigned char>(covered ? sum[c] / covered : 0);
            pixel[3] = static_cast<unsigned char>(covered * 255 / total);
        }
    exposure = unlit ? float(lit) / float(unlit) : 0;
    return true;
}

// A deferred cut-out is trusted only when the tile's top corners are background and the model covers a lit part of
// the tile; otherwise the depth or colour target did not hold this draw.
bool CutOut(const Pixels& rgba)
{
    std::size_t covered = 0, brightness = 0;
    for (std::size_t i = 0; i < rgba.size(); i += 4)
        if (rgba[i + 3] > 128) {
            ++covered;
            brightness += rgba[i] + rgba[i + 1] + rgba[i + 2];
        }
    const auto tile = rgba.size() / 4;
    return !rgba[3] && !rgba[127 * 4 + 3] && covered > tile / 50 && covered < tile * 9 / 10 &&
        brightness / covered > 3 * 8;
}

// The same view drawn over black and over white: black holds the colour premultiplied by coverage and
// white - black is 1 - coverage, so the background drops out and soft edges keep their alpha. False when nothing
// was drawn; a blank tile would replace the name-only row.
bool Matte(const Pixels& onBlack, const Pixels& onWhite, Pixels& portrait)
{
    bool drawn = false;
    for (std::size_t i = 0; i < portrait.size(); i += 4) {
        int shown = 0;
        for (std::size_t c = 0; c < 3; ++c) shown += std::max(0, onWhite[i + c] - onBlack[i + c]);
        const int alpha = 255 - std::min(255, (shown + 1) / 3);
        for (std::size_t c = 0; c < 3; ++c)
            portrait[i + c] = static_cast<unsigned char>(alpha ? std::min(255, onBlack[i + c] * 255 / alpha) : 0);
        portrait[i + 3] = static_cast<unsigned char>(alpha);
        drawn = drawn || alpha > 8;
    }
    return drawn;
}

bool Publish(Portrait& portrait, std::uint32_t actor);

// A mod-menu post effect selects DrawModel's deferred path, the one the world draws actors with: face, skin and
// hair tint shaders, hair cards, lashes and beards. RenderPrepassesAndMenus then gamma-copies the composite into
// target 63 and DrawPostFX repaints 63 with the workbench highlight, built from the albedo buffer. Portrait draws
// skip DrawPostFX so 63 keeps the composite.
using DrawPostFXFn = void (*)(Renderer*);
DrawPostFXFn originalDrawPostFX{};
void DrawPostFX(Renderer* drawing)
{
    if (drawing != renderer) originalDrawPostFX(drawing);
}

bool SkipPortraitPostFX()
{
    static const bool installed = [] {
        return fusionframework::hooks::Install(
            fusionframework::hooks::Hook{ids::CompanionPortraits::DrawPostFX, reinterpret_cast<void*>(&DrawPostFX),
                reinterpret_cast<void**>(&originalDrawPostFX)}, "companion HUD");
    }();
    return installed;
}

bool Render(Portrait& portrait, std::uint32_t actor)
{
    using namespace RE::Interface3D;
    if (!renderer) {
        renderer = Renderer::Create("B21_TeamsCompanionPortraits", RE::UI_DEPTH_PRIORITY::kHUD, 0, true);
        if (!renderer) return false;
        renderer->Offscreen_SetRenderTargetSize(OffscreenMenuSize::kFullFrame);
        renderer->Offscreen_SetPostEffect(PostEffect::kNone);
        renderer->Offscreen_SetClearRenderTarget(true);
        renderer->Offscreen_SetClearDepthStencil(true);
        renderer->customRenderTarget = renderer->customSwapTarget = -1;
        renderer->Offscreen_SetDirectionalLight(0, 0, {1, 1, 1}, 1);
        // The light travels along row 0 of its rotation (NiDirectionalLight::UpdateWorldData), like the camera
        // basis below. The angle setter lit the face from the side and DrawModel's ambient is black, so half the
        // face was black; this key light comes from above the viewer's left shoulder. CommonLib only declares
        // NiDirectionalLight; it derives singly from NiLight and NiAVObject.
        if (auto* light = reinterpret_cast<RE::NiAVObject*>(renderer->directionalLight)) {
            RE::NiPoint3 travel{-.4F, -1, -.5F};
            travel.Unitize();
            auto up = RE::NiPoint3{0, 0, 1} - travel * travel.z;
            up.Unitize();
            const auto right = travel.Cross(up);
            light->local.rotate.entry[0] = {travel.x, travel.y, travel.z, 0};
            light->local.rotate.entry[1] = {up.x, up.y, up.z, 0};
            light->local.rotate.entry[2] = {right.x, right.y, right.z, 0};
            RE::NiUpdateData update;
            light->Update(update);
            renderer->needsLightSetupOffscreen = true;
        }
        renderer->Disable();
    }
    auto* camera = renderer->nativeAspect.get();
    if (!camera) return false;
    const auto width = renderer->Offscreen_GetRenderTargetWidth(), height = renderer->Offscreen_GetRenderTargetHeight();
    if (!width || !height) return false;
    const auto distance = std::max(200.0F, portrait.radius * 4);
    camera->local.translate = portrait.focus + RE::NiPoint3{0, distance, 0};
    // FO4 stores the camera basis in rows (NiCamera::LookAtWorldPoint): view direction, up, right. Writing
    // them as columns aimed the camera straight down and every render was only the clear colour.
    // Actor-local +Y is the face side, so the camera looks back along -Y.
    camera->local.rotate.entry[0] = {0, -1, 0, 0};
    camera->local.rotate.entry[1] = {0, 0, 1, 0};
    camera->local.rotate.entry[2] = {-1, 0, 0, 0};
    const auto halfHeight = portrait.radius * 1.1F / distance;
    const auto halfWidth = halfHeight * float(width) / float(height);
    camera->viewFrustum = {-halfWidth, halfWidth, halfHeight, -halfHeight, 1, distance + portrait.radius * 4, false};
    RE::NiUpdateData update;
    camera->Update(update);
    renderer->Offscreen_Set3D(portrait.model.get());
    renderer->Offscreen_Enable3D(true);
    renderer->Enable();
    using Fn = void (*)(Renderer*);
    static REL::Relocation<Fn> draw{RE::ID::Interface3D::RenderPrepassesAndMenus};
    // The HUD's PreDisplay runs while DrawWorld leaves dynamic resolution on: under an upscaler each draw filled only the
    // target's top left, and the centre crop showed the companion small, up and to the left.
    const fusionframework::modelpreview::FullSize full{*RE::BSGraphics::RenderTargetManager::GetSingleton()};
    Pixels pixels{};
    bool drawn = false;
    if (SkipPortraitPostFX()) {
        UsePlainTechniques(*portrait.model, true);
        renderer->Offscreen_SetPostEffect(PostEffect::kModMenuHighlightAllNoPulseOrScanLines);
        renderer->Offscreen_SetBackgroundColor({0, 0, 0, 1});
        // The deferred composite ignores the directional light and DrawModel blacks out the ambient: Preston drew
        // black and Codsworth only his emissive lights. Point lights do reach it, as the inventory's three do, so
        // the portrait gets a key (the directional light's side), a fill and a rim. Their brightness in these
        // units is unknown, so the first draw is measured against its albedo and redrawn once with the rig
        // rescaled. The 2.2 power assumes gamma-encoded output over raw albedo, which grows with light^(1/2.2).
        const auto drawLit = [&](float scale, float& exposure) {
            renderer->Offscreen_ClearLights();
            struct Light { RE::NiPoint3 from; float dimmer; };
            for (auto [from, dimmer] : {Light{{.4F, 1, .5F}, 1.5F}, Light{{-.7F, 1, -.1F}, .5F}, Light{{-.3F, -1, .8F}, .75F}}) {
                from.Unitize();
                renderer->Offscreen_AddLight(portrait.focus + from * (distance * 2), {1, 1, 1}, {distance * 6, 0, 0},
                    dimmer * scale);
            }
            draw(renderer);
            return ReadDeferred(pixels, exposure);
        };
        constexpr float wanted = .85F;
        float first{}, exposure{};
        bool read = drawLit(1, first);
        exposure = first;
        if (read && first > 0 && std::abs(first / wanted - 1) > .2F)
            read = drawLit(std::clamp(std::pow(wanted / first, 2.2F), .05F, 40.0F), exposure);
        drawn = read && CutOut(pixels);
        if (!drawn)
            spdlog::warn("companion HUD: deferred portrait of {:08X} {} (lit/albedo {:.2f}); using the forward draw",
                actor, read ? "unusable" : "unreadable", exposure);
    }
    if (!drawn) {
        // Fallback: the forward draw with plain techniques, matted from black and white backgrounds. It has no
        // tints and drops blended hair cards and beards. Only the directional light lights it.
        renderer->Offscreen_ClearLights();
        UsePlainTechniques(*portrait.model, false);
        renderer->Offscreen_SetPostEffect(PostEffect::kNone);
        const auto drawOver = [&](const RE::NiColorA& background, Pixels& target) {
            renderer->Offscreen_SetBackgroundColor(background);
            draw(renderer);
            return ReadTarget(target);
        };
        Pixels onBlack{}, onWhite{};
        drawn = drawOver({0, 0, 0, 1}, onBlack) && drawOver({1, 1, 1, 1}, onWhite) && Matte(onBlack, onWhite, pixels);
    }
    renderer->Disable();
    renderer->Offscreen_Clear3D();
    if (!drawn) return false;
    portrait.capture = std::make_unique<Pixels>(pixels);
    return Publish(portrait, actor);
}

// Styles the kept capture with the current look for the native HUD.
bool Publish(Portrait& portrait, std::uint32_t)
{
    portrait.look = look;
    auto pixels = std::make_shared<Pixels>(*portrait.capture);
    portraitstyle::Apply(*pixels, look);
    portrait.styled = std::move(pixels);
    portrait.revision = ++sequence;
    return true;
}
}

RE::BSTSmartPointer<RE::ExtraDataList> EquippedExtra(RE::Actor& actor, RE::TESObjectWEAP& weapon)
{
    RE::BSTSmartPointer<RE::ExtraDataList> extra;
    if (auto* inventory = actor.inventoryList) {
        RE::BSAutoReadLock lock{inventory->rwLock};
        for (auto& item : inventory->data) {
            if (item.object != &weapon) continue;
            for (auto* stack = item.stackData.get(); stack && !extra; stack = stack->nextStack.get())
                if (stack->count && stack->IsEquipped()) extra = stack->extra;
        }
    }
    return extra;
}

void CountSupplies(RE::Actor& actor, bool stimpaks, bool grenades, Member& row)
{
    static auto* stim = forms::LookupForm<RE::AlchemyItem>(0x023736, "Fallout4.esm");
    if (stimpaks) row.stimpaks = 0;
    if (grenades) row.grenades = 0;
    auto* inventory = actor.inventoryList;
    if (!inventory) return;
    RE::BSAutoReadLock lock{inventory->rwLock};
    for (auto& item : inventory->data) {
        const auto* weapon = item.object ? item.object->As<RE::TESObjectWEAP>() : nullptr;
        const bool isStim = stimpaks && stim && item.object == stim, isGrenade = grenades && weapon && weapon->IsThrownWeapon();
        if (!isStim && !isGrenade) continue;
        int count = 0;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) count += static_cast<int>(stack->count);
        (isStim ? row.stimpaks : row.grenades) += count;
    }
}

// Locked. A render still pending keeps the last picture, so a weapon swap doesn't blink.
void SampleWeapon(RE::Actor& actor)
{
    RE::BGSObjectInstance held{nullptr, nullptr};
    actor.GetEquippedItem(&held, RE::BGSEquipIndex{0});
    auto* weapon = held.object ? held.object->As<RE::TESObjectWEAP>() : nullptr;
    if (!weapon) {
        weapons.erase(actor.formID);
        return;
    }
    namespace render = fusionframework::itemrender;
    if (auto found = render::Side(*weapon, EquippedExtra(actor, *weapon).get()); found.known && !found.pending)
        weapons[actor.formID] = std::make_shared<const fusionframework::icons::Icon>(
            fusionframework::icons::Downsample(found.icon, fusionframework::icons::kWidth));
}

void Sample(bool enabled, bool pictures, portraitstyle::Look style, portraitstyle::Framing frameAs, bool facing, icons::Source source, bool speaking,
            bool weaponIcons, bool statusIcons, bool cseIcons, bool apBar, bool stimpakCount, bool grenadeCount)
{
    const auto roster = enabled ? team::Members() : std::vector<team::Member>{};
    std::lock_guard lock(mutex);
    members.clear();
    showPortraits = pictures;
    look = style;
    framing = frameAs;
    faceCamera = facing;
    const auto* values = RE::ActorValue::GetSingleton();
    const auto now = Clock::now();
    for (const auto& member : roster) {
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(member.formID);
        if (!actor) continue;
        float health = -1;
        if (values && values->health) {
            const auto current = actor->GetActorValue(*values->health);
            const auto maximum = current - actor->GetModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, *values->health);
            if (std::isfinite(current) && std::isfinite(maximum) && maximum > 0)
                health = std::clamp(current / maximum, 0.0F, 1.0F);
        }
        // As the player's HUD: 1000 rads fill the bar.
        float rads = 0;
        if (values && values->rads)
            if (const auto radiation = actor->GetActorValue(*values->rads); std::isfinite(radiation))
                rads = std::clamp(radiation / 1000.0F, 0.0F, 1.0F);
        // Another mod's row extras.
        B21Teams_HudRow extras{};
        api::HudRow(member.formID, extras);
        std::string subtitle = extras.subtitle;
        if (auto lent = perkshare::Subtitle(member.formID); !lent.empty())
            subtitle = subtitle.empty() ? std::move(lent) : subtitle + " \xC2\xB7 " + lent;
        const bool downed = revive::Downed(*actor);
        const int drive = companionteam::DriveState(*actor);
        int status = 0;
        if (statusIcons) {
            const teamstatus::Facts facts{downed, actor->IsInCombat(), drive, drive != 2 && companionteam::InVehicle(*actor),
                companionteam::Holding(*actor, member.role),
                actor->GetCurrentScene() || actor->DoGetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal};
            const double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
            status = static_cast<int>(teamstatus::Settle(statuses[member.formID], teamstatus::Pick(facts), seconds));
        }
        members.push_back({member.formID, actor->GetDisplayFullName(), std::move(subtitle), health, rads, downed,
            member.role == companionteam::Role::Lead, extras.level > 0 ? static_cast<int>(extras.level) : -1, extras.levelUp,
            speaking && actor->IsTalking(), drive, status});
        if (apBar && values && values->actionPoints) {
            const auto current = actor->GetActorValue(*values->actionPoints);
            const auto maximum = current - actor->GetModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, *values->actionPoints);
            if (std::isfinite(current) && std::isfinite(maximum) && maximum > 0)
                members.back().ap = std::clamp(current / maximum, 0.0F, 1.0F);
        }
        if (stimpakCount || grenadeCount) CountSupplies(*actor, stimpakCount, grenadeCount, members.back());
        if (weaponIcons) SampleWeapon(*actor);
        icons::Note(*actor);
        if (pictures) {
            if (auto icon = icons::For(*actor, source, cseIcons)) {
                auto& portrait = portraits[member.formID];
                if (portrait.icon != icon) {
                    portrait.icon = icon;
                    portrait.model.reset();
                    portrait.appearance = 0;
                    portrait.capture = std::make_unique<Pixels>(*icon);
                    Publish(portrait, member.formID);
                }
                continue;
            }
            if (const auto held = portraits.find(member.formID); held != portraits.end() && held->second.icon) {
                retired.push_back(std::move(held->second));
                portraits.erase(held);
            }
        }
        if (pictures)
            if (auto* root = actor->Get3D()) {
                auto& portrait = portraits[member.formID];
                const auto appearance = Appearance(*actor);
                const bool settled = portrait.settled.Step(reinterpret_cast<std::uintptr_t>(root), appearance, now);
                if (settled && !portrait.model && now >= portrait.retry &&
                    (portrait.appearance != appearance || !portrait.styled || portrait.framing != framing || portrait.facing != faceCamera)) {
                    portrait.retry = now + std::chrono::seconds(5);
                    if (Capture(*actor, *root, portrait)) portrait.appearance = appearance;
                }
            }
    }
    std::map<std::uint32_t, Guest> shown;
    if (enabled) {
        std::lock_guard held(guestMutex);
        shown = guests;
    }
    for (const auto& [id, guest] : shown) {
        members.push_back({id, guest.name, {}, guest.health, 0, false, false, -1, false, false, 0, 0});
        if (!pictures || !guest.picture) continue;
        auto& portrait = portraits[id];
        if (portrait.icon == guest.picture) continue;
        portrait.icon = guest.picture;
        portrait.model.reset();
        portrait.appearance = 0;
        portrait.capture = std::make_unique<Pixels>(*guest.picture);
        Publish(portrait, id);
    }
    std::erase_if(statuses, [&](const auto& kept) {
        return !statusIcons || std::ranges::none_of(roster, [&](const team::Member& m) { return m.formID == kept.first; });
    });
    std::erase_if(weapons, [&](const auto& kept) {
        return !weaponIcons || std::ranges::none_of(roster, [&](const team::Member& m) { return m.formID == kept.first; });
    });
    // Kept past the roster: travel can drop a member for a moment.
    if (!pictures) {
        for (auto& [id, portrait] : portraits) retired.push_back(std::move(portrait));
        portraits.clear();
    }
}

std::vector<Row> Rows()
{
    std::lock_guard lock(mutex);
    std::vector<Row> rows;
    for (const auto& member : members) {
        Row row{member.id, member.name, member.shared, member.health, member.rads, member.downed, member.leader,
                member.level, member.levelUp, member.speaking, member.drive, member.status};
        row.ap = member.ap;
        row.stimpaks = member.stimpaks;
        row.grenades = member.grenades;
        if (const auto portrait = portraits.find(member.id); showPortraits && portrait != portraits.end() && portrait->second.styled) {
            row.portrait = std::shared_ptr<const std::uint8_t[]>(portrait->second.styled, portrait->second.styled->data());
            row.revision = portrait->second.revision;
        }
        if (const auto weapon = weapons.find(member.id); weapon != weapons.end()) row.weapon = weapon->second;
        rows.push_back(std::move(row));
    }
    return rows;
}

void RenderQueued()
{
    std::lock_guard lock(mutex);
    retired.clear();
    for (auto& [actor, portrait] : portraits)
        if (portrait.model) {
            const bool rendered = Render(portrait, actor);
            portrait.model.reset();
            if (rendered) portrait.retry = {};
            else {
                portrait.appearance = 0;
                spdlog::warn("companion HUD: portrait render failed or drew nothing for {:08X} (focus {:.0f},{:.0f},{:.0f}, "
                    "radius {:.0f}); health and name remain available", actor, portrait.focus.x, portrait.focus.y,
                    portrait.focus.z, portrait.radius);
            }
            return;
        }
    for (auto& [actor, portrait] : portraits)
        if (portrait.capture && portrait.look != look) {
            if (!Publish(portrait, actor)) spdlog::warn("companion HUD: could not restyle the portrait for {:08X}", actor);
            return;
        }
}

void SetGuest(std::uint32_t id, std::string name, float health, const std::uint8_t* rgba)
{
    std::lock_guard lock(guestMutex);
    auto& guest = guests[id];
    guest.name = std::move(name);
    guest.health = health;
    // The same picture again keeps its styled portrait.
    if (rgba && (!guest.picture || std::memcmp(guest.picture->data(), rgba, guest.picture->size()) != 0)) {
        auto picture = std::make_shared<Pixels>();
        std::memcpy(picture->data(), rgba, picture->size());
        guest.picture = std::move(picture);
    }
}

std::uint64_t Portrait(std::uint32_t id, std::uint8_t* rgba)
{
    std::lock_guard lock(mutex);
    const auto portrait = portraits.find(id);
    if (!showPortraits || portrait == portraits.end() || !portrait->second.styled) return 0;
    if (rgba) std::memcpy(rgba, portrait->second.styled->data(), portrait->second.styled->size());
    return portrait->second.revision;
}

void RemoveGuest(std::uint32_t id)
{
    {
        std::lock_guard lock(guestMutex);
        if (!guests.erase(id)) return;
    }
    std::lock_guard lock(mutex);
    std::erase_if(members, [id](const Member& member) { return member.id == id; });
    if (const auto held = portraits.find(id); held != portraits.end()) {
        retired.push_back(std::move(held->second));
        portraits.erase(held);
    }
}

void Clear()
{
    {
        std::lock_guard lock(guestMutex);
        guests.clear();
    }
    std::lock_guard lock(mutex);
    members.clear();
    for (auto& [actor, portrait] : portraits) retired.push_back(std::move(portrait));
    portraits.clear();
}
}
