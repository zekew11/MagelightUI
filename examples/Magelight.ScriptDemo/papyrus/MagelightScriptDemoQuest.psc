Scriptname MagelightScriptDemoQuest extends Quest
{The script demo's quest (MagelightScriptDemo.esp, start game enabled): it hears Magelight's events through F4SE's
 external events. It registers once, in OnInit; F4SE keeps the registrations in its co-save, so they survive save
 and load. Each callback takes exactly (string strArg, int view): one with other parameters is never called.}

Event OnInit()
    RegisterForExternalEvent("Magelight_ViewDomReady", "OnMlDomReady")
    RegisterForExternalEvent("Magelight_UIModeExited", "OnMlUIModeExited")
    RegisterForExternalEvent("Magelight_JS_mlDemoSend", "OnMlDemoSend")
    RegisterForExternalEvent("Magelight_JSResult", "OnMlJsResult")
    Debug.Trace("MagelightScriptDemoQuest: registered for Magelight's events")
EndEvent

; Every registered script hears every mod's host events: strArg names the mod (Papyrus == ignores case).
Function OnMlDomReady(string strArg, int view)
    if strArg == MagelightScriptDemo.ModId()
        Magelight.Call(view, "mlDemoEvent", "heard ViewDomReady for view " + view)
    endif
EndFunction

Function OnMlUIModeExited(string strArg, int view)
    if strArg == MagelightScriptDemo.ModId()
        Debug.Notification("Magelight script demo: UI mode closed on view " + view)
        Magelight.Call(view, "mlDemoEvent", "heard UIModeExited")
    endif
EndFunction

; The page called window.mlDemoSend(text) (the listener MagelightScriptDemo registers on the view).
Function OnMlDemoSend(string strArg, int view)
    Debug.Notification("Page to Papyrus: " + strArg)
    Magelight.PlaySound(view, "ok")
    Magelight.Call(view, "mlDemoEvent", "heard the page: " + strArg)
EndFunction

; MagelightScriptDemo.Ask's EvalAsync: strArg = token|result. strArg does not name the mod, and every script hears
; every mod's answers: act only on an answer from this demo's own view.
Function OnMlJsResult(string strArg, int view)
    if view != 0 && view == Magelight.FindView(MagelightScriptDemo.ModId(), "demo-panel")
        Debug.Notification("EvalAsync answered: " + strArg)
        Magelight.Call(view, "mlDemoEvent", "heard EvalAsync's answer")
    endif
EndFunction
