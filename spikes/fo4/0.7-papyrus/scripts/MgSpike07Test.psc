Scriptname MgSpike07Test Hidden
{Phase 0.7 spike: calls every MgSpike07 native from compiled Papyrus and shows what came back.
In game: open the console and type   cgf "MgSpike07Test.Run"}

Function Run() Global
	int version = MgSpike07.GetVersion()
	string echoed = MgSpike07.Echo("hello")
	int sum = MgSpike07.Add(2, 40)
	float half = MgSpike07.Half(5.0)
	bool inverted = MgSpike07.Invert(false)
	int thread = MgSpike07.ThreadId()
	string line = "MgSpike07Test: version " + version + ", echo '" + echoed + "', 2+40=" + sum + ", 5/2=" + half + ", not false=" + inverted + ", thread " + thread
	MgSpike07.Note(line)
	Debug.Notification(line)
	Debug.Trace(line)
EndFunction
