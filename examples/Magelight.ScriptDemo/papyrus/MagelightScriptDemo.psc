Scriptname MagelightScriptDemo Hidden
{A Magelight mod made only of a manifest (Data/Magelight/Magelight.ScriptDemo/manifest.json), a page and
 this script: it creates a view, calls into its page and plays a vanilla UI sound. From the console:
   cgf "MagelightScriptDemo.Run"          create (once) and show the view, call the page, play "ok"
   cgf "MagelightScriptDemo.Hide"         hide it, play "close"
   cgf "MagelightScriptDemo.Sound" "open"  play a sound by name (a built-in or a UI*/ITM* EditorID)
   cgf "MagelightScriptDemo.Info"         the host's version and state, as a notification}

string Function ModId() Global
    return "Magelight.ScriptDemo"
EndFunction

; The demo's view: the one an earlier Run created, else a new one (hidden until shown).
int Function DemoView() Global
    int view = Magelight.FindView(ModId(), "demo-panel")
    if view == 0
        view = Magelight.CreateView(ModId(), "demo-panel", "views/demo/index.html", 80, 360, 360, 150, "hud", "top-left", true, false)
    endif
    return view
EndFunction

Function Run() Global
    int view = DemoView()
    if view == 0
        Debug.Notification("Magelight script demo: CreateView failed: " + Magelight.GetLastError(ModId()))
        return
    endif
    Magelight.ShowView(view, true)
    ; A call made before the page is ready waits for it.
    Magelight.Call(view, "mlDemoSet", "Hello from Papyrus, game time " + Utility.GetCurrentGameTime())
    Magelight.PlaySound(view, "ok")
    Debug.Notification("Magelight script demo: view " + view + " shown")
EndFunction

Function Hide() Global
    int view = Magelight.FindView(ModId(), "demo-panel")
    if view != 0
        Magelight.ShowView(view, false)
        Magelight.PlaySound(view, "close")
    endif
EndFunction

Function Sound(string name) Global
    int view = DemoView()
    if view != 0
        Magelight.PlaySound(view, name)
    endif
EndFunction

Function Info() Global
    Debug.Notification("Magelight " + Magelight.GetVersionString() + " (" + Magelight.GetVersion() + "), ready " + Magelight.IsReady() \
        + ", UI mode " + Magelight.IsUIModeActive())
EndFunction
