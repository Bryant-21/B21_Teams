#include "pch.h"

#include "Affinity.h"
#include "Api.h"
#include "CompanionSwapGuard.h"
#include "CompanionTeam.h"
#include "Control.h"
#include "HudProvider.h"
#include "Interjections.h"
#include "PerkShare.h"
#include "Outfits.h"
#include "OwnHome.h"
#include "Parked.h"
#include "RecordText.h"
#include "Settings.h"
#include "TeamRoster.h"
#include "Tweaks.h"
#include "UiText.h"

#include "fusionframework/CoSave.h"
#include "fusionframework/Log.h"
#include "fusionframework/Require.h"
#include "fusionframework/Translations.h"

static_assert(COMMONLIB_RUNTIMECOUNT == 3);
extern "C" F4SE::PluginVersionData F4SEPlugin_Version;

namespace {

void BeforeLoad()
{
    b21teams::control::Stop();
    b21teams::interjections::Reset();
    b21teams::team::BeforeLoad();
    b21teams::companionteam::BeforeLoad();
    b21teams::hudprovider::BeforeLoad();
}

void on_message(F4SE::MessagingInterface::Message* a_msg)
{
    if (!a_msg) {
        return;
    }
    switch (a_msg->type) {
    case F4SE::MessagingInterface::kGameDataReady:
        fusionframework::translations::Load("B21_Teams");
        b21teams::recordtext::Install();
        b21teams::parked::ApplyText();
        b21teams::hudprovider::Register();
        b21teams::team::Install();
        b21teams::companionswap::Install();
        b21teams::ownhome::Install();
        b21teams::affinity::Install();
        b21teams::companionteam::Install();
        b21teams::control::Install();
        b21teams::interjections::Install();
        break;
    case F4SE::MessagingInterface::kPreSaveGame:
        b21teams::control::Stop();
        break;
    case F4SE::MessagingInterface::kPreLoadGame:
        BeforeLoad();
        break;
    case F4SE::MessagingInterface::kPostLoadGame:
    case F4SE::MessagingInterface::kNewGame:
        if (a_msg->type == F4SE::MessagingInterface::kNewGame) BeforeLoad();
        if (a_msg->type == F4SE::MessagingInterface::kNewGame || a_msg->data) {
            b21teams::recordtext::Apply();
            b21teams::parked::ApplyText();
            b21teams::team::OnGameLoaded();
            b21teams::companionteam::OnGameLoaded();
            b21teams::companionswap::OnGameLoaded();
        }
        break;
    default:
        break;
    }
}

} // namespace

// Old-gen (1.10.163) loader path. PluginVersionData (F4SEPlugin_Version) is read only by
// NG/AE F4SE; the pre-NG F4SE on 1.10.163 never sees the plugin without this classic Query
// export. NG/AE F4SE prefer the version data and ignore Query.
F4SE_EXPORT bool F4SEAPI F4SEPlugin_Query(const F4SE::QueryInterface* a_f4se, F4SE::PluginInfo* a_info)
{
    if (!a_f4se || !a_info || a_f4se->IsEditor()) return false;
    if (a_f4se->RuntimeVersion() != F4SE::RUNTIME_1_10_163) return false;
    a_info->infoVersion = F4SE::PluginInfo::kVersion;
    a_info->name = "B21_Teams";
    a_info->version = F4SEPlugin_Version.pluginVersion;
    return true;
}

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
    F4SE::InitInfo info{};
    info.log = false;
    info.trampoline = true;
    info.trampolineSize = 14;
    F4SE::Init(a_f4se, info);
    fusionframework::log::Init("B21_Teams");
    spdlog::info("B21_Teams loaded (runtime {:08X})", a_f4se->RuntimeVersion().pack());
    if (!fusionframework::require::Check("Teams", {fusionframework::require::kFramework}).empty())
        return true;
    b21teams::i18n::textSource = [](std::string_view english) { return fusionframework::translations::Text(english); };

    // Published at load so other mods find it from kGameDataReady on.
    b21teams::api::Publish();
    b21teams::settings::RegisterPage();
    // Registered at load: the Papyrus interface queues the callback until the VM exists.
    if (!b21teams::companionteam::RegisterPapyrus()) {
        spdlog::error("companion team Papyrus registration failed");
    }
    fusionframework::cosave::Add({
        .save = b21teams::companionteam::SavePending,
        .load = b21teams::companionteam::LoadPending,
        .revert = b21teams::companionteam::RevertPending,
    });
    fusionframework::cosave::Add({
        .save = b21teams::perkshare::Save,
        .load = b21teams::perkshare::Load,
        .revert = b21teams::perkshare::Revert,
    });
    fusionframework::cosave::Add({
        .save = b21teams::outfits::Save,
        .load = b21teams::outfits::Load,
        .revert = b21teams::outfits::Revert,
    });
    fusionframework::cosave::Add({
        .save = b21teams::affinity::Save,
        .load = b21teams::affinity::Load,
        .revert = b21teams::affinity::Revert,
    });
    fusionframework::cosave::Add({
        .save = b21teams::tweaks::Save,
        .load = b21teams::tweaks::Load,
        .revert = b21teams::tweaks::Revert,
    });
    b21teams::parked::Install();
    b21teams::ownhome::InstallCoSave();
    if (!fusionframework::cosave::Register('BTMS'))
        spdlog::error("companion team: co-save unavailable; a save made mid-handover drops the rejoin, and lent perks stay on load");
    if (auto* msg = F4SE::GetMessagingInterface(); !msg || !msg->RegisterListener(on_message)) {
        spdlog::error("RegisterListener failed; companion team disabled");
    }
    return true;
}
