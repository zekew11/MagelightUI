Scriptname MgSpikeD7Test Hidden
{D7 spike, from the console:
   cgf "MgSpikeD7Test.Setup"   place the receiver (MgSpikeD7.esp's activator) at the player: it registers in OnInit
   cgf "MgSpikeD7Test.Run"     fire the test event now, the mismatched one, a static call, and one 3 s later
   cgf "MgSpikeD7Test.Fire"    fire the test event once (after a save and load: does the registration survive?)}

Function Setup() Global
    Form base = Game.GetFormFromFile(0x800, "MgSpikeD7.esp")
    if !base
        MgSpikeD7.Note("Setup: MgSpikeD7.esp's activator not found - is the plugin enabled?")
        return
    endif
    ObjectReference receiver = Game.GetPlayer().PlaceAtMe(base)
    MgSpikeD7.Note("Setup: placed " + receiver + " from " + base)
EndFunction

Function Run() Global
    int n = MgSpikeD7.Fire("Magelight_D7Test", "Hello|from the plugin", 7)
    MgSpikeD7.Note("Run: Fire accepted " + n)
    n = MgSpikeD7.Fire("Magelight_D7Bad", "mismatch", 8)
    MgSpikeD7.Note("Run: Fire (mismatched callback) accepted " + n)
    MgSpikeD7.FireStatic("static", 9)
    MgSpikeD7.FireLater("Magelight_D7Test", "later", 10, 3000)
EndFunction

Function Fire() Global
    MgSpikeD7.Note("Fire: accepted " + MgSpikeD7.Fire("Magelight_D7Test", "again", 11))
EndFunction

Function OnStatic(string strArg, int view) Global
    MgSpikeD7.Note("OnStatic('" + strArg + "', " + view + ")")
EndFunction
