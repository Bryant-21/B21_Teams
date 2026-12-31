Scriptname B21:B21_Teams_Native Hidden Native

Bool Function Enabled() Global Native
Function CompanionEventsReady() Global Native
Int Function Slots() Global Native
; True while Unlimited Companion Framework owns FollowersScript: a member cannot be made lead.
Bool Function LeadBlocked() Global Native
Int Function TakePending(Actor who) Global Native
; Pass an empty array, never None: a None array here crashed the game.
ObjectReference[] Function CatchUpTargets(Actor[] followers) Global Native
; Teammates who were the player's companion and whom neither the game's aliases, the team nor another mod holds.
ObjectReference[] Function StrandedMembers() Global Native
Function Notice(String key, Actor who) Global Native
; <Count> in the text becomes the number.
Function NoticeCount(String key, Int count) Global Native
; Call right before a script moves the player: the team catches up when they arrive.
Function ExpectArrival() Global Native
; A member another mod manages (registered through the B21_Teams API): no TEAM menu, and it leaves through that mod.
Bool Function IsOwned(Actor who) Global Native
; Followers another mod runs who take our orders through that mod's own switches (OutsideFollowerRules.h). OutsideWaits is 1
; while they wait. None and -1 for everyone else.
GlobalVariable Function OutsideWaits(Actor who) Global Native
Int Function OutsideQuestID(Actor who) Global Native
String Function OutsidePlugin(Actor who) Global Native
Int Function OutsideDismissStage(Actor who) Global Native
; [Companions] bRecruitSettlers: a free, friendly adult settler no quest holds.
Bool Function CanRecruit(Actor who) Global Native
Bool Function InVehicle(Actor who) Global Native
Bool Function Downed(Actor who) Global Native
Bool Function PowerArmorOrders() Global Native
; Sends them to a power armor frame and in. None ends that order.
Function GetInFrame(Actor who, ObjectReference frame) Global Native
; A vehicle a member can be ordered into. False without a Fusion Vehicles that takes such orders.
Bool Function TakesOrders(ObjectReference ref) Global Native
; Sends them into that vehicle. False, after a notice, when they cannot use it. The order needs TeamDrives at 1 within five
; seconds and lasts until that is 0 again.
Bool Function OrderAboard(Actor who, ObjectReference vehicle) Global Native
Bool Function ClaimMove(Actor who, Bool ordered) Global Native
Function ClearLight(Actor who) Global Native
Bool Function OpenOrders(Actor who, Actor target, ObjectReference frame, ObjectReference[] pilots) Global Native
ObjectReference[] Function NearbyCombatants() Global Native
Int Function CombatSide(Actor who, Int toPlayer, Int fromPlayer, Bool teammate) Global Native
Function OutfitHome(Actor who) Global Native
Function TrackHome(Actor who) Global Native
; Where a companion lived before any settlement. None for settlers and for robots built at a workbench.
Location Function OwnHome(Actor who) Global Native
Bool Function CanAidMember(Actor who, Actor helper) Global Native
Function FinishAid(Actor who, Actor helper, Int ticket) Global Native
