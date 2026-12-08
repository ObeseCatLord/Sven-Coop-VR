// Appended to the test copy of poses.as after the captured command array.
EHandle g_monadoSender, g_monadoViewer;
uint g_monadoSample = 0, g_monadoDelivered = 0;
CConCommand g_monadoPose("svenvrmonadopose", "Submit a captured OpenXR grip sample", @SvenVRMonadoPose);
CConCommand g_monadoWatch("svenvrmonadowatch", "Subscribe to the captured OpenXR grips", @SvenVRMonadoWatch);

void SvenVRMonadoPose(const CCommand@ args)
{
    SvenVRReceivePose(cast<CBasePlayer@>(g_monadoSender.GetEntity()), args);
}

void SvenVRMonadoWatch(const CCommand@ args)
{
    SvenVRWatchFor(cast<CBasePlayer@>(g_monadoViewer.GetEntity()), args);
}

void SvenVRMonadoStart()
{
    CBasePlayer@ sender = g_PlayerFuncs.CreateBot("Monado tracked sender");
    CBasePlayer@ viewer = g_PlayerFuncs.CreateBot("Monado wave observer");
    if (sender is null || viewer is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR Monado relay FAIL: bots unavailable\n");
        return;
    }
    if (!sender.IsAlive()) g_PlayerFuncs.RespawnPlayer(sender, true, true);
    if (!viewer.IsAlive()) g_PlayerFuncs.RespawnPlayer(viewer, true, true);
    sender.pev.solid = viewer.pev.solid = SOLID_NOT;
    sender.pev.movetype = viewer.pev.movetype = MOVETYPE_NONE;
    g_EntityFuncs.SetOrigin(viewer, sender.pev.origin);
    g_monadoSender = EHandle(sender);
    g_monadoViewer = EHandle(viewer);
    g_Scheduler.SetTimeout("SvenVRMonadoNext", 0.2f);
}

void SvenVRMonadoNext()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_monadoSender.GetEntity());
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_monadoViewer.GetEntity());
    if (sender is null || viewer is null || !sender.IsAlive() || !viewer.IsConnected() ||
        g_monadoSample != g_monadoDelivered)
    {
        g_Game.AlertMessage(at_logged, "SvenVR Monado relay FAIL: sender, viewer or delivery unavailable\n");
        return;
    }
    if (g_monadoSample == g_monadoCommands.length())
    {
        g_Game.AlertMessage(at_logged, "SvenVR Monado relay PASS: forwarded the wave, tracking loss and recovery, and reliable stop reset\n");
        return;
    }
    if (g_monadoSample == 0)
        g_ConCommandSystem.ServerCommand(".svenvrmonadowatch 11 11800");
    g_ConCommandSystem.ServerCommand(g_monadoCommands[g_monadoSample]);
    ++g_monadoSample;
    if (g_svenVrSequence[sender.entindex()] != int(g_monadoSample))
    {
        g_Game.AlertMessage(at_logged, "SvenVR Monado relay FAIL: stock command parser or relay rejected sample %1\n",
            g_monadoSample);
        return;
    }
}

void SvenVRMonadoText(CBasePlayer@ recipient, const string& in payload, bool reliable)
{
    const bool stopping = g_monadoDelivered + 1 == g_monadoCommands.length();
    if (recipient !is g_monadoViewer.GetEntity() ||
        (stopping ? !reliable || payload.Find("SVIZ ") != 0 : reliable || payload.Find("SVIB ") != 0))
        return;
    ++g_monadoDelivered;
    g_Game.AlertMessage(at_logged, "SvenVR Monado TextMsg: %1\n", payload);
    g_Scheduler.SetTimeout("SvenVRMonadoNext", 0.15f);
}
