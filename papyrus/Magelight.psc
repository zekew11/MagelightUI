Scriptname Magelight Native Hidden
{Magelight UI - Papyrus tier (Fallout 4). Every function is Global; the host DLL supplies them.
 A mod is a slug (modId). Views are integer ids (0 = none). See docs/PAPYRUS.md.

 Scripts act only on script-owned mods: a mod registered by a script, or declared
 by a manifest.json that no plugin (DLL) adopted, whose storage jar is its own (not
 "default", not a plugin's session). A slug or view a plugin owns is refused
 (false / 0 / nothing, one log line per function and target); FindView, IsVisible,
 IsUIModeActive, GetUIModeView, GetLastError, GetVersion* and IsReady work for any
 mod. Every script can drive every script-owned mod's views, so keep secrets out of
 page storage.

 Strings pass through the game's string pool, which ignores case: an argument equal
 but for case to a string the game already holds arrives in that spelling. Keep
 JavaScript names (Call, RegisterListener) distinctive, or pass case-sensitive data
 in the argument of a Call.

 Host events arrive through F4SE's external events. On any script object (a quest
 script is the usual one), register once, e.g. in OnInit:
   RegisterForExternalEvent("Magelight_ViewDomReady", "OnMlDomReady")
   Function OnMlDomReady(string strArg, int view)
 The callback takes exactly (string strArg, int view): one with other parameters is
 never called, and nothing says so but the Papyrus log. strArg = the modId, or
 modId|detail where the event carries text; view = the view id. Every registered
 script hears every mod's events, so check strArg. F4SE keeps registrations in its
 co-save, so they survive save and load. Compiling RegisterForExternalEvent needs
 F4SE's script sources (its ScriptObject.psc) on the import path.
 Events: ViewDomReady, ViewLoadFailed, ViewReloaded, ViewDestroyed, UIModeEntered,
 UIModeExited, FocusDenied, DisplayResized, RenderDead, UIModeRefused.
 Magelight_LauncherOpen (strArg = your modId, view = the view id) is SetLauncherEntry's.

 JS -> Papyrus: RegisterListener(view, "save") then in the page window.save("payload");
 arrives as event Magelight_JS_save (strArg = payload). Listeners, like views, last
 for the game session: register them again after every game start.

 Papyrus -> JS: Call(view, "setState", json) invokes window.setState(json).}

; Packed host version MAJOR*10000 + MINOR*100 + PATCH (0 = Magelight not installed:
; the call errors in the log and returns 0 when the DLL is absent).
int Function GetVersion() Global Native
string Function GetVersionString() Global Native
; False when the overlay disabled itself for this session.
bool Function IsReady() Global Native

; Register (or adopt a manifest mod with the same slug). Idempotent.
bool Function RegisterMod(string modId, string displayName = "") Global Native

; htmlPath: relative to Data/Magelight/<modId>/ (the manifest layout; a page that is not
; there is refused), or absolute inside the game folder.
; w = h = 0 -> fullscreen. layer: hud | panel | popup | system.
; anchor: top-left | top-right | bottom-left | bottom-right (x/y offset from it).
int Function CreateView(string modId, string name, string htmlPath, int x, int y, int w, int h, \
    string layer = "panel", string anchor = "top-left", bool clickThrough = false, bool startVisible = false) Global Native
; A view created by the mod's manifest.json (or an earlier CreateView), by name.
int Function FindView(string modId, string name) Global Native
Function DestroyView(int view) Global Native
Function ShowView(int view, bool show) Global Native
bool Function IsVisible(int view) Global Native

; Cursor up, game controls suspended, keyboard to the page. One holder at a time:
; false = someone else holds it (see GetLastError). Escape exits unless the page has
; taken Escape; the host's toggle key (PageUp by default) always does.
bool Function RequestUIMode(int view, bool pauseGame = false) Global Native
bool Function ReleaseUIMode(string modId) Global Native
bool Function IsUIModeActive() Global Native
int Function GetUIModeView() Global Native

Function ReloadView(int view) Global Native
; window.<function>(argument) on the page.
Function Call(int view, string functionName, string argument = "") Global Native
; Evaluate raw JavaScript on the page (fire and forget; exceptions only reach the log).
Function Eval(int view, string script) Global Native
; Evaluate and get the value back, as event Magelight_JSResult (strArg = token|result) or
; Magelight_JSError (token|exception) for the view. token is yours to match.
Function EvalAsync(int view, string script, string token = "") Global Native
; action: 1 toggle UI mode, 2 toggle UI mode (paused), 3 toggle visible, 0 unbind.
; dxScancode is the DirectInput scan code (Home = 199). The host's toggle key (PageUp = 201 by
; default) is refused. Busy/denied -> false + GetLastError.
bool Function BindHotkey(int view, int dxScancode, int action) Global Native
; Punch a see-through rectangle (view pixels) in the page so the game shows there; w or h = 0 clears.
Function SetCutout(int view, int x, int y, int w, int h) Global Native
; A view hidden longer than idleMs frees its texture; showing it reloads the page (ViewDomReady
; fires again). 0 = never. Good for popups that spend most of the game hidden.
Function SetHibernate(int view, int idleMs) Global Native
; While the view holds UI mode with pauseGame, the game skips its 3D world render behind it (a
; frozen frame shows instead): for an opaque fullscreen page. Kept until changed. False when
; the player turned it off in Magelight.json, or for a view the script may not drive.
bool Function SetFreezeWorld(int view, bool freeze) Global Native
; Your own cursor over the view, one page state at a time: cursorState "arrow", "pointer" (over a clickable
; element) or "text". imagePath: a PNG or DDS up to 256x256, relative to the mod folder
; (Data/Magelight/<Mod>/ for a page there, else the page's own folder); "" clears
; the state; "none" (arrow) hides the host cursor over the view because the page draws its own. hotX/hotY
; = the pointer pixel in image pixels, height = px at 1080p (0 = the image's own), press = shrink on a
; click. The player may override it in Magelight.json.
bool Function SetCursor(int view, string cursorState, string imagePath, float hotX = 0.0, float hotY = 0.0, \
    int height = 0, bool press = false) Global Native
; Every state cleared: back to the manifest's default cursor or the host cursor.
Function ClearCursor(int view) Global Native
; Expose window.<name>(payload) on the page; each call raises event Magelight_JS_<name>.
; "magelight" and names starting "__" belong to the host's page script: false.
bool Function RegisterListener(int view, string name) Global Native
string Function GetLastError(string modId) Global Native
; Play a UI sound through the game's audio (a page cannot: Ultralight has no media stack). Names:
; "ok"/"click", "cancel", "prevnext", "focus"/"hover", "inactive" (the vanilla UIMenu* sounds),
; "open" / "close" (UISelectOn / UISelectOff), or the EditorID of any vanilla UI* or ITM* sound
; descriptor ("UIMenuPopUpGeneric"). Unknown = silent (logged once).
Function PlaySound(int view, string name) Global Native
; What the mod's pages may reach: "file" (the default: nothing over the network) or
; "loopback" (also http(s) and ws(s) to localhost or 127.0.0.1). Registers the mod if needed. "any",
; other words and a plugin's mod return false; internet reach is a plugin's call.
bool Function SetNetworkPolicy(string modId, string policy) Global Native
; Write Ultralight's memory figures and its full memory report to Magelight.log on the next frame, at most once
; every 10 seconds (a call sooner is dropped). For the console: cgf "Magelight.LogMemoryUsage".
Function LogMemoryUsage() Global Native
; A row for the view in the host's mod list: the page the host's toggle key (PageUp by default) opens while no page
; is up, so the mod needs no key of its own. title "" = the mod's display name. iconPath: a PNG or JPG up to 256 KB,
; relative to the mod folder (as SetCursor's image); "" or a missing file = a drawn letter tile. A pick opens the view
; in UI mode as a key bound with BindHotkey would, paused when pauseGame. With openEvent the host only closes the
; list, then sends the external event Magelight_LauncherOpen (strArg = modId, view = the view id) and the script opens the view
; its own way. False for a hud or click-through view, a bad icon path and a view the script may not drive. The row is kept
; until the view is destroyed or the game exits. Host 1.11.0+ (guard with GetVersion() >= 11100).
bool Function SetLauncherEntry(int view, string title = "", string iconPath = "", bool pauseGame = false, bool openEvent = false) Global Native
; Takes the view's row out of the mod list. Host 1.11.0+.
Function ClearLauncherEntry(int view) Global Native
