#pragma once

// Address Library IDs missing from upstream commonlibf4; the submodule stays on an upstream commit.
namespace b21teams::ids {
    namespace ViewCaster {
        // The instance and ViewCasterBase::QActivatePickRef that ActivateHandler::HandleEvent reads first.
        inline constexpr REL::VariantID Singleton{ 1261078, 2690449, 4797738 };
        inline constexpr REL::VariantID QActivatePickRef{ 345895, 2219544 };
    }
    namespace CompanionSwap {
        // Latent Papyrus natives on vanilla's companion-dismissal path.
        inline constexpr REL::VariantID OpenWorkshopSettlementMenuEx{ 1042762, 2253497 };
        inline constexpr REL::VariantID MessageShow{ 175806, 2252172 };
    }
    namespace Revive {
        // Actor::SetEssentialDown: OG 1.10.163 0xD98C60, AE 1.11.240 0xC83F80.
        inline constexpr REL::VariantID SetEssentialDown{ 513258, 2230033 };
    }
    namespace Command {
        // Actor::InitiateFavorPackage: OG 1.10.163 0xD81F50, NG 1.10.984 0xBE5D60, AE 1.11.240 0xC6BD30.
        inline constexpr REL::VariantID InitiateFavorPackage{ 1020961, 2229824 };
        // PlayerCharacter::CloseEnoughForPlayerToActivate(const TESObjectREFR*): farther off, activating in Command mode
        // orders the companion; closer, the player uses the thing.
        inline constexpr REL::VariantID CloseEnoughForPlayerToActivate{ 666830, 2233157 };
        // UIUtils::GetHUDTextForCommandOnTarget(COMMAND_TYPE, TESObjectREFR*) -> const char*: Command mode's prompt.
        inline constexpr REL::VariantID GetHUDTextForCommandOnTarget{ 575205, 2249710 };
    }
    namespace Interjection {
        inline constexpr REL::VariantID SayTopic{ 500225, 2254291 };
        inline constexpr REL::VariantID GetQuestStages{ 1243007, 2208460 };
    }
    namespace Formation {
        // Follower placement uses an unobstructed pathing segment to project onto the ground.
        inline constexpr REL::VariantID PathingInstance{ 358426, 2688746, 4796010 };
        inline constexpr REL::VariantID MakeLocation{ 595941, 2212579 };
        inline constexpr REL::VariantID CheckLineOfSight{ 1191533, 2300706 };
        inline constexpr REL::VariantID GetCommandState{ 780220, 2229917 };
    }
    namespace Control {
        // ToggleControlsDriven and the camera's normal first/third-person transitions.
        inline constexpr REL::VariantID Driven{ 1360499, 2234389 };
        inline constexpr REL::VariantID SetControlsDriven{ 842620, 2234387 };
        inline constexpr REL::VariantID SetAIDriven{ 1201962, 2234386 };
        inline constexpr REL::VariantID SetCameraTarget{ 569026, 2248403 };
        inline constexpr REL::VariantID ThirdPerson{ 162201, 2248348 };
        inline constexpr REL::VariantID FirstPerson{ 110083, 2248340 };
        inline constexpr REL::VariantID GetAttackAction{ 769112, 2227182 };
        inline constexpr REL::VariantID PerformAction{ 445541, 2231176 };
        inline constexpr REL::VariantID EyeLevel{ 174787, 2229895 };
        inline constexpr REL::VariantID SetLooking{ 982341, 2230029 };
        // PlayerCharacter::CanActivateAtADistance (OG 1.10.163 0xEBA720, NG 1.10.984 0xCF2000, AE 1.11.240 0xD78040)
        // admits the aim-assist actor when that cast finds nothing.
        inline constexpr REL::VariantID CanActivateAtADistance{ 631841, 2233225 };
        // Actor::GetLookAtTarget: OG 0xDAFC50, NG 0xC16CB0, AE 0xC9CC80.
        inline constexpr REL::VariantID GetLookAtTarget{ 1201082, 2230288 };
        // Actor::ChangeGunState: OG 0xE05100, NG 0xC50DC0, AE 0xCD6D90.
        inline constexpr REL::VariantID ChangeGunState{ 777817, 2231179 };
        // Projectile::SetOriginAndDirection: OG 0xFCADA0, NG 0xDBCD70, AE 0xE42EA0.
        inline constexpr REL::VariantID SetOriginAndDirection{ 1314608, 2236960 };
        // PlayerCharacter::Show1stPerson: OG 0xEA0CC0, NG 0xCD6F40, AE 0xD5CF60. Is3rdPersonVisible: OG 0xEE3CB0,
        // NG 0xD04890, AE 0xD8A8D0. WeaponFireHandler::executeHandler: OG 0xF6E370, NG 0xD79B90, AE 0xDFFBE0.
        inline constexpr REL::VariantID Show1stPerson{ 1078078, 2232949 };
        inline constexpr REL::VariantID Is3rdPersonVisible{ 893857, 2233644 };
        inline constexpr REL::VariantID WeaponFire{ 1240981, 2235360 };
    }
    namespace Tweaks {
        // Actor::CalculateEssentialProtected caches the essential and protected bits in boolFlags; OG 1.10.163
        // 0xD71E60, AE 1.11.240 0xC5B2B0. CalcFallingDamage(Actor&, float, float): OG 0xDCCFE0, AE 0xCBFC40.
        inline constexpr REL::VariantID CalculateEssentialProtected{ 1085880, 2229621 };
        inline constexpr REL::VariantID CalcFallingDamage{ 318945, 2230820 };
    }
    namespace CompanionPortraits {
        // Interface3D::Renderer::DrawPostFX: OG 1.10.163 0xAE8C10, AE 1.11.240 0xA3D920
        // (1.11.221 0xA3D610).
        inline constexpr REL::VariantID DrawPostFX{ 878870, 2222569 };
    }
}
