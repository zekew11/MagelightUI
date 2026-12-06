Scriptname MgSpikeD7 Native Hidden
{D7 spike: the plugin's natives (MgSpikeD7.dll).}

; Calls every script registered with RegisterForExternalEvent(eventName, ...) with (strArg, view).
; Returns how many dispatches the VM accepted (-1: the plugin is not ready).
int Function Fire(string eventName, string strArg, int view) Global Native
; The same from an F4SE task queued delayMs later from another thread.
Function FireLater(string eventName, string strArg, int view, int delayMs) Global Native
; DispatchStaticCall to MgSpikeD7Test.OnStatic(strArg, view).
bool Function FireStatic(string strArg, int view) Global Native
; A line in MgSpikeD7.log and the console, with the thread.
Function Note(string text) Global Native
