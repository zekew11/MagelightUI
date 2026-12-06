Scriptname MgSpike07 Native Hidden
{Phase 0.7 spike: global natives bound by MgSpike07.dll through CommonLibF4's BindNativeMethod. Each one also
prints its arguments, result and thread to the game console.}

int Function GetVersion() Global Native
string Function Echo(string text) Global Native
int Function Add(int a, int b) Global Native
float Function Half(float value) Global Native
bool Function Invert(bool value) Global Native
Function Note(string text) Global Native
int Function ThreadId() Global Native
