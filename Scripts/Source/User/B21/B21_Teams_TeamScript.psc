Scriptname B21:B21_Teams_TeamScript Extends Quest
{Light companion pool for multiple companions. Slot k holds its follower in alias 2k and its wait marker in 2k + 1.
Also runs the follow-up to swaps the native guard suppressed, the affinity events vanilla only sends for the lead,
the TEAM menu and catch-up after travel.}

FollowersScript Property Followers Auto Const Mandatory
ActorValue Property TeamWaiting Auto Const Mandatory
ActorValue Property Experience Auto Const Mandatory
GlobalVariable Property PlayerHasActiveCompanion Auto Const Mandatory
GlobalVariable Property PlayerHasActiveDogmeatCompanion Auto Const Mandatory
Faction Property HasBeenCompanionFaction Auto Const Mandatory
Faction Property DisallowedCompanionFaction Auto Const Mandatory
Keyword Property HealCompanion Auto Const Mandatory
Activator Property HomeBase Auto Const Mandatory
Message Property TeamFollowMenu Auto Const Mandatory
Message Property TeamWaitMenu Auto Const Mandatory
Perk Property InteractionPerk Auto Const Mandatory
ActorValue Property OwnMenu Auto Const Mandatory
; 1 while a member is told to drive: B21_Vehicles has them drive a vehicle of their own after the player's.
Message Property TeamDriveMenu Auto Const Mandatory
Message Property TeamFollowDriveMenu Auto Const Mandatory
ActorValue Property TeamDrives Auto Const Mandatory

Float[] xpCache
Bool menuOpen
Bool busy
Bool timeTogether
ObjectReference[] reservedFrames
Bool assigningFrames

; The native calls this at every new game and load.
Function Restore()
    If !IsRunning() && !Start()
        Debug.Trace("[B21_Teams] light companion quest failed to start", 2)
        Return
    EndIf
    busy = True
    menuOpen = False
    RegisterForCustomEvent(Followers, "CompanionChange")
    SyncInteraction()
    B21:B21_Teams_Native.CompanionEventsReady()
    Actor player = Game.GetPlayer()
    If !xpCache
        xpCache = new Float[0]
    EndIf
    ; Keep earned XP for the original slots when upgrading an existing save.
    While xpCache.Length < 16
        xpCache.Add(player.GetValue(Experience))
    EndWhile
    RegisterForRemoteEvent(player, "OnPlayerHealTeammate")
    Int slot = 0
    While slot < 16
        ReferenceAlias member = Follower(slot)
        RegisterForRemoteEvent(member, "OnCripple")
        ReconcileSlot(member.GetActorReference(), slot)
        slot += 1
    EndWhile
    KeepStranded()
    busy = False
    ; Timers are saved with the game, so only the first Restore starts the time-together clock.
    If !timeTogether
        StartTimer(600.0, 1)
        timeTogether = True
    EndIf
    TakeOverUCF()
EndFunction

; If a previous load missed CompanionChange, the vanilla lead or a dismissed actor can still hold a light slot.
Function ReconcileSlot(Actor who, Int slot)
    If !who || B21:B21_Teams_Native.IsOwned(who)
        Return
    EndIf
    If who == Followers.Companion.GetActorReference() || who == Followers.DogmeatCompanion.GetActorReference()
        If slot >= 0
            ReleaseSlot(slot)
        EndIf
    ElseIf !who.IsPlayerTeammate()
        ; Vanilla already assigned their settlement. Only remove the team's packages and modifiers.
        If slot >= 0
            ReleaseSlot(slot)
            B21:B21_Teams_Native.TrackHome(who)
        EndIf
        B21:B21_Teams_Native.OutfitHome(who)
    EndIf
EndFunction

; Unlimited Companion Framework (EFF.esp) keeps extra companions in its manager quest 000EFF: CompanionList (alias
; 18) and SideCompanions (alias 3). The team takes them into light slots, so UCF holds nobody and can be removed
; after a save. The lead is UCF's slot 0, which is vanilla's Followers.Companion, and stays lead.
Quest Function UCFManager()
    If !Game.IsPluginInstalled("EFF.esp")
        Return None
    EndIf
    Return Game.GetFormFromFile(0xEFF, "EFF.esp") as Quest
EndFunction

Function TakeOverUCF()
    Quest manager = UCFManager()
    If !manager || !B21:B21_Teams_Native.Enabled()
        Return
    EndIf
    While busy
        Utility.Wait(0.1)
    EndWhile
    busy = True
    Int taken = TakeOverFrom(manager.GetAlias(18) as RefCollectionAlias)
    taken += TakeOverFrom(manager.GetAlias(3) as RefCollectionAlias)
    busy = False
    If taken > 0
        B21:B21_Teams_Native.Notice("$B21_Teams_TookOverUCF", None)
    EndIf
EndFunction

Int Function TakeOverFrom(RefCollectionAlias companions)
    Int taken = 0
    Int i = 0
    If companions
        i = companions.GetCount() - 1
    EndIf
    While companions && i >= 0
        If TakeOver(companions.GetAt(i) as Actor)
            taken += 1
        EndIf
        i -= 1
    EndWhile
    Return taken
EndFunction

; UCF's own ClearSpecificCompanion releases them without its settlement picker or message. Called with busy held.
Bool Function TakeOver(Actor who)
    If !who || who.IsDead() || who == Followers.Companion.GetActorReference() || IsInPool(who)
        Return False
    EndIf
    If FreeSlot() < 0
        B21:B21_Teams_Native.Notice("$B21_Teams_FullStaysUCF", who)
        Return False
    EndIf
    Var[] args = new Var[1]
    args[0] = who
    Followers.CallFunction("ClearSpecificCompanion", args)
    Return AddToPool(who, True)
EndFunction

Bool Function UCFHolds(Quest manager, Actor who)
    RefCollectionAlias primary = manager.GetAlias(18) as RefCollectionAlias
    RefCollectionAlias side = manager.GetAlias(3) as RefCollectionAlias
    Return (primary && primary.Find(who) >= 0) || (side && side.Find(who) >= 0)
EndFunction

ReferenceAlias Function Follower(Int slot)
    Return GetAlias(slot * 2) as ReferenceAlias
EndFunction

ReferenceAlias Function Marker(Int slot)
    Return GetAlias(slot * 2 + 1) as ReferenceAlias
EndFunction

Int Function SlotOf(Actor who)
    Int slot = 0
    While who && slot < 16
        If Follower(slot).GetActorReference() == who
            Return slot
        EndIf
        slot += 1
    EndWhile
    Return -1
EndFunction

Bool Function IsInPool(Actor who)
    Return SlotOf(who) >= 0
EndFunction

Int Function FreeSlot()
    Int count = B21:B21_Teams_Native.Slots()
    Int slot = 0
    While slot < count
        ReferenceAlias candidate = Follower(slot)
        If candidate && !candidate.GetActorReference()
            Return slot
        EndIf
        slot += 1
    EndWhile
    Return -1
EndFunction

; Members another mod manages (B21_Teams_Native.IsOwned) pass canDoFavor = False and keep their own menu.
Bool Function AddToPool(Actor who, Bool canDoFavor)
    If !who || who.IsDead()
        Return False
    EndIf
    If IsInPool(who)
        Return True
    EndIf
    If !IsRunning() && !Start()
        Return False
    EndIf
    Int slot = FreeSlot()
    If slot < 0
        Return False
    EndIf
    ReferenceAlias destination = Follower(slot)
    If !destination || destination.GetActorReference()
        Return False
    EndIf
    destination.ForceRefTo(who)
    If destination.GetActorReference() != who
        Return False
    EndIf
    who.SetValue(TeamWaiting, 0.0)
    ; The TEAM activation entry skips members another mod gives its own menu.
    who.SetValue(OwnMenu, B21:B21_Teams_Native.IsOwned(who) as Float)
    who.SetPlayerTeammate(True, canDoFavor, True)
    who.IgnoreFriendlyHits(True)
    CompanionActorScript companion = who as CompanionActorScript
    If companion
        companion.SetNotShowOnStealthMeter(True)
        SetCompanionKeywords(companion, True)
        If xpCache && slot < xpCache.Length
            xpCache[slot] = Game.GetPlayer().GetValue(Experience)
        EndIf
    EndIf
    who.EvaluatePackage()
    Return True
EndFunction

; Mirrors CompanionDataToggle: ClearCompanion took these keywords away when the lead was demoted.
Function SetCompanionKeywords(CompanionActorScript companion, Bool present)
    Keyword[] keywords = companion.KeywordsToAddWhileCurrentCompanion
    Int i = 0
    While keywords && i < keywords.Length
        If present
            companion.AddKeyword(keywords[i])
        Else
            companion.RemoveKeyword(keywords[i])
        EndIf
        i += 1
    EndWhile
EndFunction

; Empties a slot without touching its actor's teammate state, for someone who became the vanilla lead or is leaving.
Function ReleaseSlot(Int slot)
    CancelFrame(slot)
    Actor who = Follower(slot).GetActorReference()
    ObjectReference marker = Marker(slot).GetReference()
    Follower(slot).Clear()
    If who
        B21:B21_Teams_Native.ClearLight(who)
    EndIf
    Marker(slot).Clear()
    If marker
        marker.DisableNoWait()
        marker.Delete()
    EndIf
    If who
        who.SetValue(TeamWaiting, 0.0)
        who.SetValue(TeamDrives, 0.0)
        who.EvaluatePackage()
    EndIf
EndFunction

; A light vanilla or modded companion goes home by their own AI. Owned members leave through their own mod instead.
Function SendHome(Actor who)
    If Leads(who)
        who.SetValue(TeamDrives, 0.0)
        Followers.DismissCompanion(who)
        Return
    EndIf
    Int slot = SlotOf(who)
    If slot < 0 || B21:B21_Teams_Native.IsOwned(who)
        Return
    EndIf
    ReleaseSlot(slot)
    If who.IsDoingFavor()
        who.SetCommandState(False)
    EndIf
    who.SetCanDoCommand(False)
    who.SetPlayerTeammate(False)
    who.IgnoreFriendlyHits(False)
    CompanionActorScript companion = who as CompanionActorScript
    If companion
        companion.SetNotShowOnStealthMeter(False)
        SetCompanionKeywords(companion, False)
    EndIf
    who.EvaluatePackage()
    B21:B21_Teams_Native.TrackHome(who)
    B21:B21_Teams_Native.OutfitHome(who)
EndFunction

; From the TEAM menu's home picker: 0 their own home, 1 a settlement the player picks, 2 the player's current settlement.
; Backing out of the picker, or choice 2 outside the player's settlements, keeps them on the team.
Function SendHomeTo(Actor who, Int choice)
    If !who || SlotOf(who) < 0 || B21:B21_Teams_Native.IsOwned(who)
        Return
    EndIf
    WorkshopParentScript workshops = Followers.WorkshopParent
    If choice == 0
        GoOwnHome(who)
    ElseIf choice == 1
        If !workshops || !workshops.AddPermanentActorToWorkshopPlayerChoice(who)
            Return
        EndIf
    ElseIf choice == 2
        WorkshopScript here
        If workshops
            here = workshops.GetWorkshopFromLocation(Game.GetPlayer().GetCurrentLocation())
        EndIf
        If !here || !here.OwnedByPlayer
            B21:B21_Teams_Native.Notice("$B21_Teams_NoSettlementHere", None)
            Return
        EndIf
        workshops.AddPermanentActorToWorkshopPUBLIC(who, here.GetWorkshopID())
    EndIf
    SendHome(who)
EndFunction

; Out of any settlement, their own packages walk them to where they lived before. Settlers keep their settlement.
Function GoOwnHome(Actor who)
    Location home = B21:B21_Teams_Native.OwnHome(who)
    WorkshopNPCScript settler = who as WorkshopNPCScript
    If !home || !settler
        Return
    EndIf
    If settler.GetWorkshopID() > -1
        Followers.WorkshopParent.RemoveActorFromWorkshopPUBLIC(settler)
    EndIf
    ; The game names this place the next time they are dismissed.
    CompanionActorScript companion = who as CompanionActorScript
    DogmeatActorScript dog = who as DogmeatActorScript
    If companion
        companion.HomeLocation = home
    ElseIf dog
        dog.HomeLocation = home
    EndIf
    who.EvaluatePackage()
EndFunction

Function SetWaiting(Actor who, Bool waiting)
    Int slot = SlotOf(who)
    If slot < 0
        Return
    EndIf
    If waiting
        CancelFrame(slot)
        ; HomeBase has no 3D and MoveTo waits for 3D, so each wait places a fresh marker instead of moving the old one.
        ReferenceAlias destination = Marker(slot)
        ObjectReference previous = destination.GetReference()
        ObjectReference marker = who.PlaceAtMe(HomeBase, 1, True, False, False)
        If !marker
            Return
        EndIf
        destination.ForceRefTo(marker)
        If previous
            previous.DisableNoWait()
            previous.Delete()
        EndIf
        who.SetValue(TeamWaiting, 1.0)
        who.SetValue(TeamDrives, 0.0)
    Else
        who.SetValue(TeamWaiting, 0.0)
    EndIf
    who.EvaluatePackage()
EndFunction

Bool Function IsWaiting(Actor who)
    Return who && who.GetValue(TeamWaiting) == 1.0
EndFunction

Bool Function IsDriving(Actor who)
    Return who && who.GetValue(TeamDrives) == 1.0
EndFunction

Event FollowersScript.CompanionChange(FollowersScript akSender, Var[] akArgs)
    HandleCompanionChange(akArgs[0] as Actor, akArgs[1] as Bool)
EndEvent

; Each CompanionChange arrives on its own thread. Doing one at a time keeps a handler from clearing a slot that
; another one has just refilled.
Function HandleCompanionChange(Actor who, Bool joined)
    If !who
        Return
    EndIf
    While busy
        Utility.Wait(0.1)
    EndWhile
    busy = True
    If joined
        Int slot = SlotOf(who)
        If slot >= 0
            ReleaseSlot(slot)
        EndIf
        Quest manager = UCFManager()
        If manager && B21:B21_Teams_Native.Enabled() && UCFHolds(manager, who) && TakeOver(who)
            B21:B21_Teams_Native.Notice("$B21_Teams_TookOverUCF", None)
        EndIf
        KeepStranded()
    Else
        Int pending = B21:B21_Teams_Native.TakePending(who)
        If pending == 1
            KeepLight(who)
        ElseIf pending == 2
            RestoreDogmeat(who)
        ElseIf pending == 3
            RestoreLead(who)
        Else
            ReconcileSlot(who, SlotOf(who))
        EndIf
    EndIf
    busy = False
EndFunction

; The dismissal can arrive before the recruit's own CompanionChange event.
Function KeepLight(Actor who)
    Actor lead = AwaitLead(who)
    Int recruitSlot = SlotOf(lead)
    If recruitSlot >= 0
        ReleaseSlot(recruitSlot)
    EndIf
    Int stale = SlotOf(who)
    If stale >= 0 && !who.IsPlayerTeammate()
        ReleaseSlot(stale)
    EndIf
    If !AddToPool(who, True)
        B21:B21_Teams_Native.Notice("$B21_Teams_FullLeaves", who)
    EndIf
EndFunction

; SetCompanion fills the vanilla slot just after the dismissal this event reports.
Actor Function AwaitLead(Actor previous)
    Int tries = 0
    Actor lead = Followers.Companion.GetActorReference()
    While (!lead || lead == previous) && tries < 50
        Utility.Wait(0.1)
        lead = Followers.Companion.GetActorReference()
        tries += 1
    EndWhile
    If lead == previous
        Return None
    EndIf
    Return lead
EndFunction

; Someone can stay a teammate whom nothing moves: SetDogmeatCompanion puts a second dog into the game's only dog alias
; without dismissing the first, SetCompanion overwrites the lead when the newcomer is already in
; CurrentCompanionFaction, and a removed follower mod leaves its followers behind. Called with busy held.
Function KeepStranded()
    ; The lead's own event can come before the newcomer's, whose light slot may be the only one free.
    Actor holder = Followers.DogmeatCompanion.GetActorReference()
    ReconcileSlot(holder, SlotOf(holder))
    ObjectReference[] stranded = B21:B21_Teams_Native.StrandedMembers()
    Int i = 0
    While stranded && i < stranded.Length
        Actor who = stranded[i] as Actor
        If who && who != Followers.DogmeatCompanion.GetActorReference() && who != Followers.Companion.GetActorReference() && \
            !IsInPool(who)
            Keep(who)
        EndIf
        i += 1
    EndWhile
EndFunction

; The native calls this when someone stayed stranded for five seconds.
Function KeepStrandedNow()
    If busy
        Return
    EndIf
    busy = True
    KeepStranded()
    busy = False
EndFunction

Function Keep(Actor who)
    ; Left over, it hides the talk that recruits them and makes SetCompanion skip the next dismissal.
    who.RemoveFromFaction(Followers.CurrentCompanionFaction)
    ; The game sends this for every other companion who leaves its aliases; Survival resets their bleedout with it.
    Followers.SendCompanionChangeEvent(who, False)
    If B21:B21_Teams_Native.Enabled() && AddToPool(who, True)
        If !Followers.IsFollowing(who)
            SetWaiting(who, True)
        ElseIf !who.Is3DLoaded()
            who.MoveTo(Game.GetPlayer())
        EndIf
        Return
    EndIf
    who.IgnoreFriendlyHits(False)
    who.SetPlayerTeammate(False)
    who.EvaluatePackage()
    B21:B21_Teams_Native.TrackHome(who)
    If B21:B21_Teams_Native.Enabled()
        B21:B21_Teams_Native.Notice("$B21_Teams_FullLeaves", who)
    EndIf
EndFunction

; A recruit dismissed Dogmeat: replay SetDogmeatCompanion without its dismissal of the new lead. If another dog took
; the alias meanwhile, this one stays on the team in a light slot.
Function RestoreDogmeat(Actor dog)
    Actor holder = Followers.DogmeatCompanion.GetActorReference()
    If holder == dog
        Return
    ElseIf holder
        If !AddToPool(dog, True)
            B21:B21_Teams_Native.Notice("$B21_Teams_FullLeaves", dog)
        EndIf
        Return
    EndIf
    Followers.DogmeatCompanion.ForceRefTo(dog)
    dog.IgnoreFriendlyHits(True)
    dog.SetPlayerTeammate(True, True, True)
    dog.AddToFaction(HasBeenCompanionFaction)
    Followers.FollowerFollow(dog)
    Followers.FollowerSetDistanceMedium(dog)
    AOScript.GetScript().DogmeatLoading()
    Followers.SendCompanionChangeEvent(dog, True)
    PlayerHasActiveDogmeatCompanion.SetValue(1.0)
EndFunction

; Recruiting Dogmeat dismissed the lead: put them back the way SetCompanion does, minus its dismissals. If someone
; else became lead meanwhile, the old lead stays on the team in a light slot.
Function RestoreLead(Actor lead)
    Int tries = 0
    While !Followers.DogmeatCompanion.GetActorReference() && tries < 50
        Utility.Wait(0.1)
        tries += 1
    EndWhile
    If Followers.Companion.GetActorReference()
        If !AddToPool(lead, True)
            B21:B21_Teams_Native.Notice("$B21_Teams_FullLeaves", lead)
        EndIf
        Return
    EndIf
    Followers.Companion.ForceRefTo(lead)
    Followers.CompanionDataToggle(True, True)
    Followers.FollowerFollow(lead)
    Followers.FollowerSetDistanceMedium(lead)
    Followers.SendCompanionChangeEvent(lead, True)
    PlayerHasActiveCompanion.SetValue(1.0)
EndFunction

Function MakeLead(Actor who)
    If who && !who.IsDead() && (who as CompanionActorScript) && !who.IsInFaction(DisallowedCompanionFaction)
        ; Promoting a team member: UCF's SetCompanion would only move them into its own slots.
        If SlotOf(who) >= 0 && B21:B21_Teams_Native.LeadBlocked()
            B21:B21_Teams_Native.Notice("$B21_Teams_LeadAfterUCF", None)
            Return
        EndIf
        Followers.SetCompanion(who)
    EndIf
EndFunction

Function SyncInteraction()
    Actor player = Game.GetPlayer()
    Bool enabled = B21:B21_Teams_Native.Enabled()
    If enabled && !player.HasPerk(InteractionPerk)
        player.AddPerk(InteractionPerk, False)
    ElseIf !enabled && player.HasPerk(InteractionPerk)
        player.RemovePerk(InteractionPerk)
    EndIf
EndFunction

Function OpenTeamMenu(Actor who)
    If menuOpen || !who || !B21:B21_Teams_Native.Enabled() || B21:B21_Teams_Native.IsOwned(who) || \
        who.IsDoingFavor() || B21:B21_Teams_Native.Downed(who)
        Return
    EndIf
    Bool lead = who == Followers.Companion.GetActorReference()
    If !lead && !IsInPool(who) && !B21:B21_Teams_Native.OutsideWaits(who)
        ; Another mod's follower in CurrentCompanionFaction gets the prompt too.
        B21:B21_Teams_Native.Notice("$B21_Teams_OwnSystem", who)
        Return
    EndIf
    If who.GetCurrentScene()
        B21:B21_Teams_Native.Notice("$B21_Teams_Busy", who)
        Return
    EndIf
    If B21:B21_Teams_Native.OpenOrders(who, None, None, new ObjectReference[0]) || lead || !IsInPool(who)
        Return
    EndIf
    ; Keep the original message choices if the Fusion menu could not register.
    menuOpen = True
    Bool waiting = IsWaiting(who)
    Bool driving = IsDriving(who)
    ; Nothing reads TeamDrives without B21_Vehicles, so driving isn't offered.
    Bool canDrive = Game.IsPluginInstalled("B21_Vehicles.esp")
    Int choice
    If waiting
        choice = TeamWaitMenu.Show()
    ElseIf !canDrive
        choice = TeamFollowMenu.Show()
    ElseIf driving
        choice = TeamDriveMenu.Show()
    Else
        choice = TeamFollowDriveMenu.Show()
    EndIf
    If choice == 0
        SetWaiting(who, !waiting)
    ElseIf choice == 1
        who.OpenInventory(True)
    ElseIf choice == 2
        MakeLead(who)
    ElseIf choice == 3
        SendHome(who)
    ElseIf choice == 4 && canDrive && !waiting
        ToggleDriver(who)
    EndIf
    menuOpen = False
EndFunction

Event Actor.OnPlayerHealTeammate(Actor akSender, Actor akTeammate)
    HealedTeammate(akTeammate)
EndEvent

; Vanilla sends HealCompanion only for the lead.
Function HealedTeammate(Actor teammate)
    If SlotOf(teammate) >= 0 && (teammate as CompanionActorScript)
        FollowersScript.SendAffinityEvent(Self, HealCompanion)
    EndIf
EndFunction

Event ReferenceAlias.OnCripple(ReferenceAlias akSender, ActorValue akActorValue, Bool abCrippled)
    Crippled(akSender.GetActorReference(), akActorValue, abCrippled)
EndEvent

; Vanilla registers OnCripple only on its Companion alias.
Function Crippled(Actor who, ActorValue limb, Bool crippled)
    If crippled && who && (who as CompanionActorScript)
        Followers.SendAffinityCrippledEvent(who, limb, isCompanion = True)
    EndIf
EndFunction

Event OnTimer(Int aiTimerID)
    If aiTimerID == 1
        AdventureTogether()
        StartTimer(600.0, 1)
    EndIf
EndEvent

; CompanionActorScript.HandleWithPlayer only runs for the lead and keeps its XP cache private, so the team keeps one
; per slot and applies the same public gain.
Function AdventureTogether()
    Actor player = Game.GetPlayer()
    Float xp = player.GetValue(Experience)
    Int slot = 0
    While xpCache && slot < xpCache.Length
        CompanionActorScript companion = Follower(slot).GetActorReference() as CompanionActorScript
        If companion && companion.GetDistance(player) <= 10000.0 && xp >= xpCache[slot] + 1.0
            Float gain = companion.GetWithPlayerAffinityGain()
            If gain > 0.0
                companion.ModAffinity(gain)
            EndIf
        EndIf
        xpCache[slot] = xp
        slot += 1
    EndWhile
EndFunction

; The native picks who to move (B21_Teams_Native.CatchUpTargets); actors in a scene stay for it.
Function CatchUp()
    Actor player = Game.GetPlayer()
    ; GetPlayerFollowers returns None when nobody follows, and the native can't take a None array.
    Actor[] following = Game.GetPlayerFollowers()
    If !following
        following = new Actor[0]
    EndIf
    ObjectReference[] targets = B21:B21_Teams_Native.CatchUpTargets(following)
    Int i = 0
    While targets && i < targets.Length
        If targets[i] && !targets[i].GetCurrentScene()
            targets[i].MoveTo(player)
        EndIf
        i += 1
    EndWhile
EndFunction

; Console: cqf B21_Teams_Quest MaxAffinity
; A cheat for testing: the lead and every light companion with a companion script go to full affinity. Threshold scenes
; queue as in the base game (the Infatuation perk comes with its scene); a level a quest still gates stops below it.
Function MaxAffinity()
    Int raised = 0
    If RaiseAffinity(Followers.Companion.GetActorReference() as CompanionActorScript)
        raised += 1
    EndIf
    Int slot = 0
    While slot < 16
        If RaiseAffinity(Follower(slot).GetActorReference() as CompanionActorScript)
            raised += 1
        EndIf
        slot += 1
    EndWhile
    B21:B21_Teams_Native.NoticeCount("$B21_Teams_CountMaxAffinity", raised)
EndFunction

Bool Function RaiseAffinity(CompanionActorScript companion)
    If !companion || companion.IsDead()
        Return False
    EndIf
    companion.SetAffinity(companion.MaxAffinity)
    Return True
EndFunction

; Console: cqf B21_Teams_Quest RecruitAll [most to add]
; A cheat: fills the team with vanilla companions and Dogmeat, met or not. Without a number cqf passes 0: no limit.
Function RecruitAll(Int aiMax = 0)
    If !B21:B21_Teams_Native.Enabled()
        B21:B21_Teams_Native.Notice("$B21_Teams_MultipleOff", None)
        Return
    EndIf
    If aiMax <= 0
        aiMax = 100
    EndIf
    Int added = 0
    added += Recruit(0x002F25, "Fallout4.esm", aiMax - added) ; Nick
    added += Recruit(0x002F1F, "Fallout4.esm", aiMax - added) ; Piper
    added += Recruit(0x01A4D7, "Fallout4.esm", aiMax - added) ; Preston
    added += Recruit(0x01CA7D, "Fallout4.esm", aiMax - added) ; Codsworth
    added += Recruit(0x079305, "Fallout4.esm", aiMax - added) ; Cait
    added += Recruit(0x102249, "Fallout4.esm", aiMax - added) ; Curie
    added += Recruit(0x05DE4D, "Fallout4.esm", aiMax - added) ; Danse
    added += Recruit(0x050976, "Fallout4.esm", aiMax - added) ; Deacon
    added += Recruit(0x022615, "Fallout4.esm", aiMax - added) ; Hancock
    added += Recruit(0x02A8A7, "Fallout4.esm", aiMax - added) ; MacCready
    added += Recruit(0x03F2BB, "Fallout4.esm", aiMax - added) ; Strong
    added += Recruit(0x0E210A, "Fallout4.esm", aiMax - added) ; X6-88
    added += Recruit(0x00FF12, "DLCRobot.esm", aiMax - added) ; Ada
    added += Recruit(0x014602, "DLCCoast.esm", aiMax - added) ; Longfellow
    added += Recruit(0x00A5B1, "DLCNukaWorld.esm", aiMax - added) ; Gage
    added += AddDogmeat(aiMax - added)
    B21:B21_Teams_Native.NoticeCount("$B21_Teams_CountJoined", added)
EndFunction

Function Summon(Actor who)
    If who.IsDisabled()
        who.Enable()
    EndIf
    who.RemoveFromFaction(DisallowedCompanionFaction)
    who.AddToFaction(HasBeenCompanionFaction)
    ; Is3DLoaded alone misses a companion in a loaded cell out of sight, who then never arrives.
    Actor player = Game.GetPlayer()
    If !who.Is3DLoaded() || who.GetDistance(player) > 1024.0
        who.MoveTo(player)
    EndIf
EndFunction

Int Function Recruit(Int id, String plugin, Int room)
    If room <= 0 || !Game.IsPluginInstalled(plugin)
        Return 0
    EndIf
    Actor who = Game.GetFormFromFile(id, plugin) as Actor
    Actor lead = Followers.Companion.GetActorReference()
    If !who || who.IsDead() || who == lead || IsInPool(who)
        Return 0
    EndIf
    If !lead
        Summon(who)
        MakeLead(who)
        Return 1
    EndIf
    While busy
        Utility.Wait(0.1)
    EndWhile
    busy = True
    Int added = 0
    If FreeSlot() >= 0
        Summon(who)
        added = AddToPool(who, True) as Int
    EndIf
    busy = False
    Return added
EndFunction

Int Function AddDogmeat(Int room)
    Actor dog = Game.GetFormFromFile(0x01D162, "Fallout4.esm") as Actor
    If room <= 0 || !dog || dog.IsDead() || dog == Followers.DogmeatCompanion.GetActorReference() || IsInPool(dog) || \
        (Followers.DogmeatCompanion.GetActorReference() && FreeSlot() < 0)
        Return 0
    EndIf
    Summon(dog)
    RestoreDogmeat(dog)
    Return 1
EndFunction

; Console: cqf B21_Teams_Quest RecruitPiper, and so on.
Function RecruitDogmeat()
    RecruitOne(0x01D162, "Fallout4.esm")
EndFunction

Function RecruitNick()
    RecruitOne(0x002F25, "Fallout4.esm")
EndFunction

Function RecruitPiper()
    RecruitOne(0x002F1F, "Fallout4.esm")
EndFunction

Function RecruitPreston()
    RecruitOne(0x01A4D7, "Fallout4.esm")
EndFunction

Function RecruitCodsworth()
    RecruitOne(0x01CA7D, "Fallout4.esm")
EndFunction

Function RecruitCait()
    RecruitOne(0x079305, "Fallout4.esm")
EndFunction

Function RecruitCurie()
    RecruitOne(0x102249, "Fallout4.esm")
EndFunction

Function RecruitDanse()
    RecruitOne(0x05DE4D, "Fallout4.esm")
EndFunction

Function RecruitDeacon()
    RecruitOne(0x050976, "Fallout4.esm")
EndFunction

Function RecruitHancock()
    RecruitOne(0x022615, "Fallout4.esm")
EndFunction

Function RecruitMacCready()
    RecruitOne(0x02A8A7, "Fallout4.esm")
EndFunction

Function RecruitStrong()
    RecruitOne(0x03F2BB, "Fallout4.esm")
EndFunction

Function RecruitX6()
    RecruitOne(0x0E210A, "Fallout4.esm")
EndFunction

Function RecruitAda()
    RecruitOne(0x00FF12, "DLCRobot.esm")
EndFunction

Function RecruitLongfellow()
    RecruitOne(0x014602, "DLCCoast.esm")
EndFunction

Function RecruitGage()
    RecruitOne(0x00A5B1, "DLCNukaWorld.esm")
EndFunction

Function RecruitOne(Int id, String plugin)
    If !B21:B21_Teams_Native.Enabled()
        B21:B21_Teams_Native.Notice("$B21_Teams_MultipleOff", None)
        Return
    EndIf
    If !Game.IsPluginInstalled(plugin)
        B21:B21_Teams_Native.Notice("$B21_Teams_NotInstalled", None)
        Return
    EndIf
    Actor who = Game.GetFormFromFile(id, plugin) as Actor
    Int added
    If id == 0x01D162
        added = AddDogmeat(1)
    Else
        added = Recruit(id, plugin, 1)
    EndIf
    If added > 0
        B21:B21_Teams_Native.Notice("$B21_Teams_Joined", who)
    Else
        B21:B21_Teams_Native.Notice("$B21_Teams_NotJoined", who)
    EndIf
EndFunction

; [Companions] bRecruitSettlers, from the RECRUIT activate choice or Team orders. The settler keeps their workshop and
; its assignment; Send home walks them back to it. They never lead: they have no companion script.
Function RecruitSettler(Actor who)
    If !who || !B21:B21_Teams_Native.CanRecruit(who)
        B21:B21_Teams_Native.Notice("$B21_Teams_CantRecruit", who)
        Return
    EndIf
    While busy
        Utility.Wait(0.1)
    EndWhile
    busy = True
    Bool added = FreeSlot() >= 0 && AddToPool(who, True)
    busy = False
    If added
        B21:B21_Teams_Native.Notice("$B21_Teams_Joined", who)
    Else
        B21:B21_Teams_Native.Notice("$B21_Teams_NotJoined", who)
    EndIf
EndFunction

; Console: cqf B21_Teams_Quest RecruitMerchants [most to add]
; A cheat: brings the unique settlement merchants to the player as light members, met, sent to a settlement or not.
; Send home with [Commands] bSendHomeChoice on can then settle them in a settlement of the player's.
Function RecruitMerchants(Int aiMax = 0)
    If !B21:B21_Teams_Native.Enabled()
        B21:B21_Teams_Native.Notice("$B21_Teams_MultipleOff", None)
        Return
    EndIf
    If aiMax <= 0
        aiMax = 100
    EndIf
    Int added = 0
    added += RecruitMerchant(0x190047, aiMax - added) ; Doc Anderson
    added += RecruitMerchant(0x036D72, aiMax - added) ; Anne Hargraves
    added += RecruitMerchant(0x192357, aiMax - added) ; Ron Staples
    added += RecruitMerchant(0x03EFF3, aiMax - added) ; Trader Rylee
    added += RecruitMerchant(0x02F2A7, aiMax - added) ; Smiling Larry
    added += RecruitMerchant(0x10D56D, aiMax - added) ; The Scribe
    added += RecruitMerchant(0x02A82C, aiMax - added) ; Tina De Luca
    added += RecruitMerchant(0x031FB4, aiMax - added) ; Vault-Tec rep (Goodneighbor)
    B21:B21_Teams_Native.NoticeCount("$B21_Teams_CountJoined", added)
EndFunction

; Like Recruit, without making them a companion (HasBeenCompanionFaction) or the lead.
Int Function RecruitMerchant(Int id, Int room)
    Actor who = Game.GetFormFromFile(id, "Fallout4.esm") as Actor
    If room <= 0 || !who || who.IsDead() || IsInPool(who) || who == Followers.Companion.GetActorReference()
        Return 0
    EndIf
    While busy
        Utility.Wait(0.1)
    EndWhile
    busy = True
    Int added = 0
    If FreeSlot() >= 0
        If who.IsDisabled()
            who.Enable()
        EndIf
        Actor player = Game.GetPlayer()
        If !who.Is3DLoaded() || who.GetDistance(player) > 1024.0
            who.MoveTo(player)
        EndIf
        added = AddToPool(who, True) as Int
    EndIf
    busy = False
    Return added
EndFunction

Bool Function ManagedLight(Actor who)
    Return who && !B21:B21_Teams_Native.IsOwned(who) && IsInPool(who)
EndFunction

Bool Function Leads(Actor who)
    Return who && who == Followers.Companion.GetActorReference() && !B21:B21_Teams_Native.IsOwned(who)
EndFunction

; The TEAM menu's lead orders: Command, Carry equipment, vehicles and power armor.
Bool Function Orderable(Actor who)
    Return ManagedLight(who) || Leads(who)
EndFunction

Bool Function Available(Actor who)
    Return who && !who.IsDead() && !who.IsDisabled() && !who.GetCurrentScene() && !who.IsDoingFavor() && \
        !B21:B21_Teams_Native.Downed(who) && !B21:B21_Teams_Native.InVehicle(who)
EndFunction

Function RefreshFollow(Actor who)
    If ManagedLight(who) && Available(who)
        who.EvaluatePackage()
    EndIf
EndFunction

Function Unstick(Actor who)
    If Available(who) && !IsWaiting(who)
        MoveBehind(who, False)
    EndIf
EndFunction

Bool Function MoveBehind(Actor who, Bool ordered)
    Actor player = Game.GetPlayer()
    Int slot = SlotOf(who)
    If slot < 0
        If who == Followers.Companion.GetActorReference()
            slot = 16
        ElseIf who == Followers.DogmeatCompanion.GetActorReference()
            slot = 17
        Else
            Return False
        EndIf
    EndIf
    If !B21:B21_Teams_Native.ClaimMove(who, ordered)
        Return False
    EndIf
    Float angle = player.GetAngleZ() + 180.0 + ((slot + 2) % 5 - 2) * 24.0
    Float radius = 126.0 + ((slot + 2) / 5) * 52.0
    who.MoveTo(player, Math.Sin(angle) * radius, Math.Cos(angle) * radius, 0.0, False)
    Return True
EndFunction

Function OrdersAt(ObjectReference aim)
    Actor player = Game.GetPlayer()
    Actor who = aim as Actor
    ObjectReference[] pilots = new ObjectReference[0]
    Bool vehicle = B21:B21_Teams_Native.TakesOrders(aim)
    If vehicle
        Int seat = 0
        While seat <= 16
            Actor rider = ArmorMember(seat)
            If rider && VehicleReady(rider)
                pilots.Add(rider)
            EndIf
            seat += 1
        EndWhile
    EndIf
    If vehicle && pilots.Length > 0
        B21:B21_Teams_Native.OpenOrders(None, None, aim, pilots)
    ElseIf who && who != player && (who.IsPlayerTeammate() || IsInPool(who))
        B21:B21_Teams_Native.OpenOrders(who, None, None, pilots)
    ElseIf B21:B21_Teams_Native.PowerArmorOrders() && IsFrame(aim)
        Int slot = 0
        While slot < 16
            Actor member = Follower(slot).GetActorReference()
            If member && ArmorReady(member)
                pilots.Add(member)
            EndIf
            slot += 1
        EndWhile
        If pilots.Length > 0
            B21:B21_Teams_Native.OpenOrders(None, None, aim, pilots)
        Else
            B21:B21_Teams_Native.Notice("$B21_Teams_ArmorNone", None)
        EndIf
    Else
        Actor target = who
        ; A settler under the crosshair stays the target: the native offers to recruit them.
        If !B21:B21_Teams_Native.CanRecruit(target)
            If !AttackTarget(target)
                target = player.GetCombatTarget()
            EndIf
            If !AttackTarget(target)
                target = None
            EndIf
        EndIf
        B21:B21_Teams_Native.OpenOrders(None, target, None, pilots)
    EndIf
EndFunction

Bool Function VehicleReady(Actor who)
    Return Orderable(who) && Available(who) && NearbyForArmor(who) && !who.GetSitState() && !who.GetSleepState()
EndFunction

; From Command mode or the orders menu: into that vehicle, and they stay in it until LeaveVehicle.
Function OrderVehicle(Actor who, ObjectReference vehicle)
    If who.IsDoingFavor()
        ; SetCommandState alone leaves the player in Command mode with them.
        who.SetCanDoCommand(False)
        who.SetCanDoCommand(True)
    EndIf
    B21:B21_Teams_Native.GetInFrame(who, None)
    If !Orderable(who) || !Available(who) || !B21:B21_Teams_Native.OrderAboard(who, vehicle)
        Return
    EndIf
    CancelFrame(ArmorSlot(who))
    If IsWaiting(who)
        SetWaiting(who, False)
    ElseIf Holds(who)
        Followers.FollowerFollow(who)
    EndIf
    who.SetValue(TeamDrives, 1.0)
EndFunction

; Out of the vehicle they were ordered into, or no longer on the way to it, then the order that got them out.
Function LeaveVehicle(Actor who, Int kind)
    who.SetValue(TeamDrives, 0.0)
    Int tries = 0
    While (B21:B21_Teams_Native.InVehicle(who) || who.IsDoingFavor()) && tries < 20
        Utility.Wait(0.5)
        tries += 1
    EndWhile
    MemberOrder(who, Game.GetPlayer(), kind)
EndFunction

Function CommandMember(Actor who)
    If !Orderable(who) || !Available(who)
        Return
    EndIf
    If IsWaiting(who)
        SetWaiting(who, False)
    EndIf
    CancelFrame(ArmorSlot(who))
    who.SetCanDoCommand(True)
    who.SetCommandState(True)
EndFunction

Function TradeMember(Actor who)
    If Orderable(who) && Available(who)
        who.OpenInventory(True)
    EndIf
EndFunction

Function ToggleDriver(Actor who)
    If Orderable(who) && !IsWaiting(who) && Game.IsPluginInstalled("B21_Vehicles.esp")
        CancelFrame(ArmorSlot(who))
        who.SetValue(TeamDrives, (!IsDriving(who)) as Float)
    EndIf
EndFunction

; B21Teams_Order. Recheck the actual aliases after the player has chosen.
Function MemberOrder(Actor who, ObjectReference target, Int kind)
    If !Available(who) || B21:B21_Teams_Native.IsOwned(who)
        Return
    EndIf
    If who == Followers.Companion.GetActorReference() || who == Followers.DogmeatCompanion.GetActorReference()
        If kind == 0
            Followers.FollowerFollow(who)
        ElseIf kind == 1
            CancelFrame(ArmorSlot(who))
            Followers.FollowerWait(who)
        EndIf
        who.EvaluatePackage()
        Return
    EndIf
    If !ManagedLight(who)
        Return
    EndIf
    If kind == 0 || kind == 1
        SetWaiting(who, kind == 1)
    ElseIf kind == 2 && !IsWaiting(who) && !IsDriving(who) && !who.IsInCombat()
        If !MoveBehind(who, True) && who.Is3DLoaded()
            who.PathToReference(Game.GetPlayer(), 1.0)
        EndIf
    ElseIf kind == 3 && !IsWaiting(who) && AttackTarget(target as Actor)
        who.StartCombat(target as Actor, True)
    EndIf
EndFunction

; An order to a follower another mod runs (OutsideFollowerRules.h): move that mod's switch and nothing else, so their talk
; and ours agree. They stay out of the team's slots.
Function OutsideOrder(Actor who, ObjectReference target, Int kind)
    GlobalVariable waits = B21:B21_Teams_Native.OutsideWaits(who)
    If !waits || !Available(who)
        Return
    EndIf
    If kind == 0 || kind == 1
        If waits.GetValue() != kind as Float
            waits.SetValue(kind as Float)
            who.EvaluatePackage(True)
        EndIf
    ElseIf kind == 2 && waits.GetValue() == 0.0 && !who.IsInCombat()
        If who.Is3DLoaded()
            who.PathToReference(Game.GetPlayer(), 1.0)
        Else
            who.MoveTo(Game.GetPlayer())
        EndIf
    ElseIf kind == 3 && waits.GetValue() == 0.0 && AttackTarget(target as Actor)
        who.StartCombat(target as Actor, True)
    ElseIf kind == 8 && who.IsInPowerArmor()
        who.SwitchToPowerArmor(None)
    ElseIf kind == 10
        ; Their own script ends a wait when the command needs it.
        who.SetCommandState(True)
    ElseIf kind == 11
        who.OpenInventory(True)
    ElseIf kind == 13
        Quest core = Game.GetFormFromFile(B21:B21_Teams_Native.OutsideQuestID(who), B21:B21_Teams_Native.OutsidePlugin(who)) as Quest
        core.SetStage(B21:B21_Teams_Native.OutsideDismissStage(who))
    EndIf
EndFunction

Function ArmorOrder(Actor who, Int kind)
    If !who
        Return
    EndIf
    If who == Game.GetPlayer()
        who = None
    EndIf
    OrderArmor(who, kind == 7, False)
EndFunction

; Power armor orders count the lead as the slot after the light ones.
Actor Function ArmorMember(Int slot)
    If slot == 16
        Return Followers.Companion.GetActorReference()
    EndIf
    Return Follower(slot).GetActorReference()
EndFunction

Int Function ArmorSlot(Actor who)
    If Leads(who)
        Return 16
    EndIf
    Return SlotOf(who)
EndFunction

Bool Function Holds(Actor who)
    Return IsWaiting(who) || (Leads(who) && !Followers.IsFollowing(who))
EndFunction

Bool Function IsFrame(ObjectReference frame)
    ; isPowerArmorFrame belongs to the worn armor, not the furniture.
    Return frame && (frame.GetBaseObject() as Furniture) && frame.HasKeyword(Game.GetFormFromFile(0x03430B, "Fallout4.esm") as Keyword)
EndFunction

Bool Function NearbyForArmor(ObjectReference ref)
    Actor player = Game.GetPlayer()
    Cell place = ref.GetParentCell()
    If !place || !ref.Is3DLoaded() || ref.GetDistance(player) > 2000.0
        Return False
    EndIf
    Return place == player.GetParentCell() || (!place.IsInterior() && ref.GetWorldSpace() && ref.GetWorldSpace() == player.GetWorldSpace())
EndFunction

Bool Function FreeFrame(ObjectReference frame, Bool chosen)
    If !frame || frame.IsDeleted() || frame.IsDisabled() || !IsFrame(frame) || !NearbyForArmor(frame)
        Return False
    EndIf
    If frame.IsDestroyed() || frame.IsActivationBlocked() || frame.IsLocked() || frame.IsQuestItem() || frame.IsFurnitureInUse()
        Return False
    EndIf
    If !frame.HasOwner()
        Return True
    EndIf
    Actor player = Game.GetPlayer()
    Return chosen && (frame.GetActorRefOwner() == player || frame.GetActorOwner() == player.GetActorBase() || frame.GetFactionOwner() == (Game.GetFormFromFile(0x01C21C, "Fallout4.esm") as Faction))
EndFunction

; Danse's permanent suit only comes off at scripted story beats.
Bool Function StorySuit(Actor who)
    Return who == Game.GetFormFromFile(0x05DE4D, "Fallout4.esm") || who.HasKeyword(Game.GetFormFromFile(0x249612, "Fallout4.esm") as Keyword)
EndFunction

Bool Function ArmorReady(Actor who)
    Return Orderable(who) && Available(who) && NearbyForArmor(who) && !who.GetSitState() && !who.GetSleepState() && !StorySuit(who) && \
        !who.IsInPowerArmor() && !who.IsChild() && who.HasKeyword(Game.GetFormFromFile(0x013794, "Fallout4.esm") as Keyword)
EndFunction

ObjectReference Function NearestFrame(Actor who, ObjectReference[] frames)
    ObjectReference best
    Float distance = 2000.0
    Int i = 0
    While frames && i < frames.Length
        ObjectReference candidate = frames[i]
        If candidate && reservedFrames.Find(candidate) < 0 && who.GetDistance(candidate) <= distance && FreeFrame(candidate, False) && who.WouldRefuseCommand(candidate) == 0
            best = candidate
            distance = who.GetDistance(candidate)
        EndIf
        i += 1
    EndWhile
    Return best
EndFunction

; Power armor sync with the player: goes out without a notice when nobody can follow.
Function SyncArmor(Int kind)
    OrderArmor(None, kind == 7, True)
EndFunction

Function EnterFrame(Actor who, ObjectReference frame)
    If who && frame
        AssignArmor(who, frame, False)
    EndIf
EndFunction

Function OrderArmor(Actor who, Bool enter, Bool quiet)
    If enter
        AssignArmor(who, None, quiet)
    Else
        ExitArmor(who, quiet)
    EndIf
EndFunction

Function AssignArmor(Actor requested, ObjectReference chosen, Bool quiet)
    If !B21:B21_Teams_Native.PowerArmorOrders()
        Return
    EndIf
    If assigningFrames
        If !quiet
            B21:B21_Teams_Native.Notice("$B21_Teams_ArmorBusy", None)
        EndIf
        Return
    EndIf
    assigningFrames = True
    If !reservedFrames
        reservedFrames = new ObjectReference[0]
    EndIf
    ; Older saves hold one without the lead's place.
    While reservedFrames.Length < 17
        reservedFrames.Add(None)
    EndWhile
    ObjectReference[] frames
    If chosen
        If reservedFrames.Find(chosen) >= 0 || !FreeFrame(chosen, True)
            assigningFrames = False
            B21:B21_Teams_Native.Notice("$B21_Teams_ArmorUnavailable", None)
            Return
        EndIf
    Else
        frames = Game.GetPlayer().FindAllReferencesWithKeyword(Game.GetFormFromFile(0x03430B, "Fallout4.esm"), 2000.0)
    EndIf
    Int slot = 0
    Bool sent = False
    While slot < reservedFrames.Length
        Actor who = ArmorMember(slot)
        If who && !reservedFrames[slot] && (who == requested || (!requested && !Holds(who) && !IsDriving(who))) && ArmorReady(who)
            ObjectReference frame = chosen
            If !frame
                frame = NearestFrame(who, frames)
            EndIf
            If frame && who.GetDistance(frame) <= 2000.0 && who.WouldRefuseCommand(frame) == 0
                ; Claim before starting a latent walk so everyone can approach different frames together.
                reservedFrames[slot] = frame
                Var[] args = new Var[4]
                args[0] = slot
                args[1] = who
                args[2] = frame
                args[3] = chosen != None
                CallFunctionNoWait("WalkToFrame", args)
                sent = True
            EndIf
        EndIf
        slot += 1
    EndWhile
    assigningFrames = False
    If !sent && !quiet
        ArmorNobody(requested)
    EndIf
EndFunction

Function ArmorNobody(Actor requested)
    If requested
        B21:B21_Teams_Native.Notice("$B21_Teams_ArmorRefused", requested)
    Else
        B21:B21_Teams_Native.Notice("$B21_Teams_ArmorNone", None)
    EndIf
EndFunction

; The order reaches members who wait or are still getting in. The sync leaves those who wait as they are.
Function ExitArmor(Actor requested, Bool quiet)
    If !B21:B21_Teams_Native.PowerArmorOrders()
        Return
    EndIf
    Int slot = 0
    Bool sent = False
    While slot < 17
        Actor who = ArmorMember(slot)
        If who && (who == requested || (!requested && !(quiet && Holds(who)))) && Orderable(who)
            Bool entering = reservedFrames && slot < reservedFrames.Length && reservedFrames[slot]
            CancelFrame(slot)
            If entering || who.IsInPowerArmor()
                Var[] args = new Var[3]
                args[0] = slot
                args[1] = who
                args[2] = quiet
                CallFunctionNoWait("LeaveArmor", args)
                sent = True
            EndIf
        EndIf
        slot += 1
    EndWhile
    If !sent && !quiet
        ArmorNobody(requested)
    EndIf
EndFunction

; SwitchToPowerArmor only asks. The game drops it while someone is still getting in, and first walks them to a free spot
; when they have no room to step out, so ask again until they are out.
Function LeaveArmor(Int slot, Actor who, Bool quiet)
    Int waited = 0
    While !who.IsInPowerArmor() && waited < 32
        If waited > 8 && !who.GetSitState()
            Return
        EndIf
        Utility.Wait(0.25)
        waited += 1
    EndWhile
    String problem
    Int tries = 0
    While tries < 4 && who.IsInPowerArmor()
        ; A new order to get in replaces this one.
        If who.IsDead() || who.IsDisabled() || ArmorMember(slot) != who || (reservedFrames && slot < reservedFrames.Length && reservedFrames[slot])
            Return
        EndIf
        tries += 1
        If StorySuit(who)
            problem = "$B21_Teams_ArmorStory"
            tries = 4
        ElseIf !who.Is3DLoaded()
            problem = "$B21_Teams_ArmorFar"
            tries = 4
        Else
            If Available(who)
                problem = "$B21_Teams_ArmorStuck"
                who.SwitchToPowerArmor(None)
            Else
                problem = "$B21_Teams_Busy"
            EndIf
            waited = 0
            While waited < 24 && who.IsInPowerArmor()
                Utility.Wait(0.25)
                waited += 1
            EndWhile
        EndIf
    EndWhile
    If !quiet && who.IsInPowerArmor()
        B21:B21_Teams_Native.Notice(problem, who)
    EndIf
EndFunction

Function CancelFrame(Int slot)
    If reservedFrames && slot >= 0 && slot < reservedFrames.Length
        reservedFrames[slot] = None
    EndIf
EndFunction

Function WalkToFrame(Int slot, Actor who, ObjectReference frame, Bool chosen)
    If who && frame && reservedFrames[slot] == frame && ArmorMember(slot) == who && ArmorReady(who) && FreeFrame(frame, chosen)
        B21:B21_Teams_Native.GetInFrame(who, frame)
        ; Keep the reservation until they are in, or have come no closer for ten seconds. The entry animation is shorter.
        Float nearest = who.GetDistance(frame)
        Int still = 0
        While !who.IsInPowerArmor() && still < 20 && reservedFrames[slot] == frame && ArmorMember(slot) == who && !B21:B21_Teams_Native.Downed(who)
            Utility.Wait(0.5)
            still += 1
            If who.GetDistance(frame) < nearest - 16.0
                nearest = who.GetDistance(frame)
                still = 0
            EndIf
        EndWhile
        B21:B21_Teams_Native.GetInFrame(who, None)
        who.EvaluatePackage(!who.IsInPowerArmor())
    EndIf
    If reservedFrames[slot] != frame
        Return
    EndIf
    reservedFrames[slot] = None
    If !who.IsInPowerArmor()
        B21:B21_Teams_Native.Notice("$B21_Teams_ArmorRefused", who)
    EndIf
EndFunction

; CombatOrderRules.h: -1 outsider, 0 excluded, 1 player/light, 2 vanilla, 3 friendly local.
Int Function CombatSideOf(Actor who, Actor player)
    If !who
        Return 0
    ElseIf who == player
        Return B21:B21_Teams_Native.CombatSide(who, 0, 0, False)
    EndIf
    Return B21:B21_Teams_Native.CombatSide(who, who.GetFactionReaction(player), player.GetFactionReaction(who), who.IsPlayerTeammate())
EndFunction

Bool Function AttackTarget(Actor target)
    Actor player = Game.GetPlayer()
    Return target && target != player && target.Is3DLoaded() && target.IsHostileToActor(player) && CombatSideOf(target, player) == -1
EndFunction

Function StopFighting()
    ObjectReference[] nearby = B21:B21_Teams_Native.NearbyCombatants()
    If !nearby
        Return
    EndIf
    Actor player = Game.GetPlayer()
    Int[] sides = new Int[nearby.Length]
    Bool[] friendlyFire = new Bool[nearby.Length]
    Bool[] otherFight = new Bool[nearby.Length]
    Int i = 0
    While i < nearby.Length
        sides[i] = CombatSideOf(nearby[i] as Actor, player)
        i += 1
    EndWhile

    ; StopCombatAlarm clears every attacker. Check incoming and outgoing fights before stopping either side.
    i = 0
    While i < nearby.Length
        Actor fighter = nearby[i] as Actor
        If fighter
            Actor[] targets = fighter.GetAllCombatTargets()
            Actor current = fighter.GetCombatTarget()
            If current
                If !targets
                    targets = new Actor[0]
                EndIf
                If targets.Find(current) < 0
                    targets.Add(current)
                EndIf
            EndIf
            Int j = 0
            While targets && j < targets.Length
                Actor opponent = targets[j]
                If opponent && opponent != fighter && !opponent.IsDead()
                    Int k = nearby.Find(opponent)
                    If k >= 0 && sides[i] > 0 && sides[k] > 0 && (sides[i] != 3 || sides[k] != 3) && \
                        fighter.GetFactionReaction(opponent) != 1 && opponent.GetFactionReaction(fighter) != 1
                        friendlyFire[i] = True
                        friendlyFire[k] = True
                    Else
                        otherFight[i] = True
                        If k >= 0
                            otherFight[k] = True
                        EndIf
                    EndIf
                EndIf
                j += 1
            EndWhile
        EndIf
        i += 1
    EndWhile
    i = 0
    While i < nearby.Length
        Actor who = nearby[i] as Actor
        If friendlyFire[i] && !otherFight[i] && sides[i] != 2 && CombatSideOf(who, player) == sides[i] && who.GetDistance(player) <= 4000.0
            who.StopCombat()
            who.StopCombatAlarm()
        EndIf
        i += 1
    EndWhile
EndFunction

Function HelpUp(Actor who)
    If who
        B21:B21_Teams_Native.FinishAid(who, Game.GetPlayer(), 0)
    EndIf
EndFunction

Function AidMember(Actor who, ObjectReference helperRef, Int ticket)
    Actor helper = helperRef as Actor
    If !B21:B21_Teams_Native.CanAidMember(who, helper) || helper.IsDoingFavor()
        Return
    EndIf
    If helper.GetDistance(who) > 140.0 && !helper.PathToReference(who, 1.0)
        Return
    EndIf
    If !B21:B21_Teams_Native.CanAidMember(who, helper) || helper.GetDistance(who) > 180.0 || helper.IsDoingFavor()
        Return
    EndIf
    Idle aidIdle = Game.GetFormFromFile(0x0C30F9, "Fallout4.esm") as Idle
    If helper.IsInPowerArmor()
        aidIdle = Game.GetFormFromFile(0x2167C0, "Fallout4.esm") as Idle
    EndIf
    If Game.IsPluginInstalled("DLCRobot.esm") && who.HasKeyword(Game.GetFormFromFile(0x004F13, "DLCRobot.esm") as Keyword)
        If helper.IsInPowerArmor()
            aidIdle = Game.GetFormFromFile(0x01030C, "DLCRobot.esm") as Idle
        Else
            aidIdle = Game.GetFormFromFile(0x00F65E, "DLCRobot.esm") as Idle
        EndIf
    EndIf
    helper.PlayIdleWithTarget(aidIdle, who)
    Utility.Wait(1.2)
    B21:B21_Teams_Native.FinishAid(who, helper, ticket)
EndFunction

Quest Function ParkedQuest()
    Return Game.GetFormFromFile(0x920, "B21_Teams.esp") as Quest
EndFunction

Function StartParked()
    Quest tracker = ParkedQuest()
    If tracker && !tracker.IsRunning() && !tracker.IsStarting()
        tracker.Start()
    EndIf
EndFunction

Function ShowParked(Actor who, Int index)
    Quest tracker = ParkedQuest()
    If !tracker || !tracker.IsRunning() || !who
        Return
    EndIf
    ReferenceAlias entry = tracker.GetAlias(index) as ReferenceAlias
    If !entry
        Return
    EndIf
    If entry.GetReference() != who
        If tracker.IsObjectiveDisplayed(index + 1)
            tracker.SetObjectiveDisplayed(index + 1, False)
        EndIf
        entry.ForceRefTo(who)
    EndIf
    If entry.GetReference() == who
        tracker.SetObjectiveDisplayed(index + 1, True)
    EndIf
EndFunction

Function HideParked(Int index)
    Quest tracker = ParkedQuest()
    If tracker && tracker.IsObjectiveDisplayed(index + 1)
        tracker.SetObjectiveDisplayed(index + 1, False)
    EndIf
EndFunction

Function ClearParked(Int index)
    HideParked(index)
    ReferenceAlias entry = ParkedQuest().GetAlias(index) as ReferenceAlias
    If entry
        entry.Clear()
    EndIf
EndFunction
