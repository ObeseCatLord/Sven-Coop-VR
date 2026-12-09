// Appended to the test copy of poses.as after the captured command array.
EHandle g_monadoSender, g_monadoViewer;
uint g_monadoSample = 0, g_monadoDelivered = 0;
uint g_monadoCueBeams = 0;
bool g_monadoCuePrivate = true;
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

class SvenVRTestUsable : ScriptBaseEntity
{
    void Spawn()
    {
        self.pev.solid = SOLID_BBOX;
        self.pev.movetype = MOVETYPE_NONE;
        g_EntityFuncs.SetSize(self.pev, Vector(-3, -3, -3), Vector(3, 3, 3));
        g_EntityFuncs.SetOrigin(self, self.pev.origin);
    }

    int ObjectCaps()
    {
        return self.pev.targetname == "blocker" ? 0 : FCAP_IMPULSE_USE;
    }
}

void SvenVRMonadoCueBeam(CBasePlayer@ viewer, int life)
{
    if (life != 2)
        return;
    ++g_monadoCueBeams;
    if (viewer !is g_monadoSender.GetEntity()) g_monadoCuePrivate = false;
}

bool SvenVRMonadoCheckCue(CBasePlayer@ sender)
{
    Vector oldAngles = sender.pev.v_angle;
    Vector start = sender.EyePosition(), forward, right, up;
    TraceResult trace;
    for (int yaw = 0; yaw < 360; yaw += 45)
    {
        sender.pev.v_angle = Vector(0, yaw, 0);
        g_EngineFuncs.AngleVectors(sender.pev.v_angle, forward, right, up);
        g_Utility.TraceLine(start, start + forward * 64, dont_ignore_monsters, dont_ignore_glass, sender.edict(), trace);
        if (trace.flFraction == 1 && trace.fStartSolid == 0) break;
    }
    if (trace.flFraction < 1 || trace.fStartSolid != 0)
        return false;
    CBaseEntity@ target = g_EntityFuncs.Create("svenvr_test_usable", start + forward * 32, g_vecZero, false);
    if (target is null)
        return false;
    int slot = sender.entindex();
    g_ConCommandSystem.ServerCommand(".svenvrmonadopose cue");
    g_ConCommandSystem.ServerCommand(".svenvrmonadopose cue");
    bool visibleAndThrottled = g_monadoCueBeams == 2 && g_monadoCuePrivate;
    CBaseEntity@ blocker = g_EntityFuncs.Create("svenvr_test_usable", start + forward * 16, g_vecZero, false);
    if (blocker is null)
        return false;
    blocker.pev.targetname = "blocker";
    g_svenVrNextUseCue[slot] = 0;
    g_ConCommandSystem.ServerCommand(".svenvrmonadopose cue");
    bool occluded = g_monadoCueBeams == 2;
    blocker.pev.solid = SOLID_NOT;
    g_EntityFuncs.SetOrigin(blocker, start + forward * 96);
    g_EntityFuncs.SetOrigin(target, start + forward * 96);
    g_svenVrNextUseCue[slot] = 0;
    g_ConCommandSystem.ServerCommand(".svenvrmonadopose cue");
    bool outOfReach = g_monadoCueBeams == 2;
    g_EntityFuncs.Remove(blocker);
    g_EntityFuncs.Remove(target);
    sender.pev.v_angle = oldAngles;
    return visibleAndThrottled && occluded && outOfReach;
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
    g_ConCommandSystem.ServerCommand(".svenvrmonadopose 0 4");
    if (!SvenVRMonadoCheckCue(sender))
    {
        g_Game.AlertMessage(at_logged, "SvenVR Monado relay FAIL: use cue visibility, privacy, or rate limit\n");
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR Monado use cue PASS: private, rate-limited, in range and unobstructed\n");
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
