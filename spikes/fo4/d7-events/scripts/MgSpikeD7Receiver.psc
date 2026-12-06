Scriptname MgSpikeD7Receiver extends ObjectReference
{D7 spike: the receiver, on MgSpikeD7.esp's activator. A placed copy registers for the events with F4SE's
 RegisterForExternalEvent (the signature D7 chose: string strArg, int view).}

Event OnInit()
    Register()
EndEvent

Function Register()
    RegisterForExternalEvent("Magelight_D7Test", "OnMlTest")
    ; A callback whose parameters do not match what the plugin sends: what does the VM do?
    RegisterForExternalEvent("Magelight_D7Bad", "OnMlBad")
    MgSpikeD7.Note("receiver " + self + " registered for Magelight_D7Test and Magelight_D7Bad")
EndFunction

Function OnMlTest(string strArg, int view)
    MgSpikeD7.Note("OnMlTest('" + strArg + "', " + view + ") on " + self)
    Debug.Notification("D7: OnMlTest('" + strArg + "', " + view + ")")
EndFunction

Function OnMlBad(string strArg)
    MgSpikeD7.Note("OnMlBad('" + strArg + "') ran - the VM called a callback with the wrong parameters")
EndFunction
