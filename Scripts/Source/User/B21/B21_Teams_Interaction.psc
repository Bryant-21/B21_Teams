Scriptname B21:B21_Teams_Interaction Extends Perk

B21:B21_Teams_TeamScript Property Team Auto Const Mandatory

Event OnEntryRun(Int auiEntryID, ObjectReference akTarget, Actor akOwner)
    If akOwner == Game.GetPlayer()
        If auiEntryID == 1
            Team.HelpUp(akTarget as Actor)
        ElseIf auiEntryID == 0
            Team.OpenTeamMenu(akTarget as Actor)
        ElseIf auiEntryID == 2
            Team.RecruitSettler(akTarget as Actor)
        EndIf
    EndIf
EndEvent
