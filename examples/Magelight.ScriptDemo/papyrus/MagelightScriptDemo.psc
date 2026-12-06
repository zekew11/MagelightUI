Scriptname MagelightScriptDemo Hidden
{A Magelight mod made of a manifest (Data/Magelight/Magelight.ScriptDemo/manifest.json), a page, this script and
 a quest (MagelightScriptDemo.esp, MagelightScriptDemoQuest.psc) that hears Magelight's events. From the console:
   cgf "MagelightScriptDemo.Run"          create (once a session) and show the view, call the page, play "ok"
   cgf "MagelightScriptDemo.Open"         give the page the cursor (UI mode): click "Send to Papyrus", Escape closes
   cgf "MagelightScriptDemo.Ask"          EvalAsync on the page: the quest shows the answer
   cgf "MagelightScriptDemo.Throw"        a script error in the page, and one the page leaves uncaught: the page
                                          keeps running (Magelight.log names both; the stack checks of CLAUDE.md
                                          invariant 1, run under a crash logger)
   cgf "MagelightScriptDemo.Hide"         hide it, play "close"
   cgf "MagelightScriptDemo.Sound" "open"  play a sound by name (a built-in or a UI*/ITM* EditorID)
   cgf "MagelightScriptDemo.Info"         the host's version and state, as a notification}

string Function ModId() Global
    return "Magelight.ScriptDemo"
EndFunction

; The demo's view: the one created earlier this session, else a new one (hidden until shown). Views and listeners
; last for the game session, so a new view gets its listener here. A panel, not a hud view: a hud view is
; click-through and cannot take UI mode (Open).
int Function DemoView() Global
    int view = Magelight.FindView(ModId(), "demo-panel")
    if view == 0
        view = Magelight.CreateView(ModId(), "demo-panel", "views/demo/index.html", 80, 360, 360, 230, "panel", "top-left", false, false)
        if view != 0
            Magelight.RegisterListener(view, "mlDemoSend")
        endif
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

Function Open() Global
    int view = DemoView()
    if view != 0
        Magelight.ShowView(view, true)
        if !Magelight.RequestUIMode(view)
            Debug.Notification("Magelight script demo: UI mode refused: " + Magelight.GetLastError(ModId()))
        endif
    endif
EndFunction

Function Ask() Global
    int view = Magelight.FindView(ModId(), "demo-panel")
    if view != 0
        Magelight.EvalAsync(view, "document.title + ', ' + document.querySelectorAll('*').length + ' elements'", "title")
    endif
EndFunction

Function Throw() Global
    int view = DemoView()
    if view != 0
        Magelight.ShowView(view, true)
        ; Thrown inside the host's evaluation: arrives as Magelight_JSError (not registered by the quest).
        Magelight.EvalAsync(view, "throw new Error('Magelight script demo: a thrown error')", "throw")
        ; Left uncaught by the page: a timer's throw reaches no handler, then the page is called again.
        Magelight.Eval(view, "setTimeout(function () { throw new Error('Magelight script demo: an uncaught error'); }, 0)")
        Magelight.Call(view, "mlDemoSet", "After the errors: the page still answers")
    endif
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
