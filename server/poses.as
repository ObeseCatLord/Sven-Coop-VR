const string g_svenVrBeam = "sprites/laserbeam.spr";
array<EHandle> g_svenVrViewers;
array<int> g_svenVrNonce;
array<bool> g_svenVrRelative;
array<int> g_svenVrSequence;
array<float> g_svenVrNextPose;
array<bool> g_svenVrReported;
array<bool> g_svenVrAccepted;
int g_svenVrSprite = 0;

CClientCommand g_svenVrWatch("svenvrwatch", "Enable or disable SvenVR avatar poses", @SvenVRWatch);
CClientCommand g_svenVrPose("svenvrpose", "Submit a SvenVR v1 hand pose", @SvenVRPose);

void PluginInit()
{
    g_Module.ScriptInfo.SetAuthor("Sven Co-op VR");
    g_Module.ScriptInfo.SetContactInfo("https://github.com/ObeseCatLord/Sven-Coop-VR");
}

void MapInit()
{
    g_svenVrViewers.resize(0);
    g_svenVrNonce.resize(0);
    g_svenVrRelative.resize(0);
    g_svenVrSequence.resize(0);
    g_svenVrNextPose.resize(0);
    g_svenVrReported.resize(0);
    g_svenVrAccepted.resize(0);
    g_svenVrViewers.resize(g_Engine.maxClients + 1);
    g_svenVrNonce.resize(g_Engine.maxClients + 1);
    g_svenVrRelative.resize(g_Engine.maxClients + 1);
    g_svenVrSequence.resize(g_Engine.maxClients + 1);
    g_svenVrNextPose.resize(g_Engine.maxClients + 1);
    g_svenVrReported.resize(g_Engine.maxClients + 1);
    g_svenVrAccepted.resize(g_Engine.maxClients + 1);
    g_svenVrSprite = g_Game.PrecacheModel(g_svenVrBeam);
}

void SvenVRWatch(const CCommand@ args)
{
    CBasePlayer@ player = g_ConCommandSystem.GetCurrentPlayer();
    if (player is null || args.ArgC() < 2)
        return;
    int slot = player.entindex();
    if (slot <= 0 || uint(slot) >= g_svenVrViewers.length())
        return;
    int nonce;
    if (args.ArgC() == 3 && (args[1] == "2" || args[1] == "3") &&
        SvenVRInt(args[2], 10000, 99999, nonce))
    {
        bool alreadyViewing = g_svenVrViewers[slot].GetEntity() is player && g_svenVrNonce[slot] == nonce;
        g_svenVrViewers[slot] = EHandle(player);
        g_svenVrNonce[slot] = nonce;
        g_svenVrRelative[slot] = args[1] == "3";
        if (!alreadyViewing)
            g_EngineFuncs.ClientPrintf(player, print_console, "SvenVR model IK viewing enabled\n");
    }
    else if (args.ArgC() == 2 && args[1] == "1")
    {
        g_svenVrViewers[slot] = EHandle(player);
        g_svenVrNonce[slot] = 0;
        g_svenVrRelative[slot] = false;
        g_EngineFuncs.ClientPrintf(player, print_console, "SvenVR watching enabled\n");
    }
    else if (args[1] == "0")
        g_svenVrViewers[slot] = EHandle();
}

bool SvenVRInt(const string& in value, int low, int high, int& out number)
{
    if (value.Length() == 0 || value.Length() > 5)
        return false;
    number = atoi(value);
    return number >= low && number <= high && value == ("" + number);
}

void SvenVRBeam(CBasePlayer@ viewer, const Vector& in from, const Vector& in to, bool left)
{
    NetworkMessage message(MSG_ONE_UNRELIABLE, NetworkMessages::SVC_TEMPENTITY, viewer.edict());
    message.WriteByte(TE_BEAMPOINTS);
    message.WriteCoord(from.x);
    message.WriteCoord(from.y);
    message.WriteCoord(from.z);
    message.WriteCoord(to.x);
    message.WriteCoord(to.y);
    message.WriteCoord(to.z);
    message.WriteShort(g_svenVrSprite);
    message.WriteByte(0); // frame
    message.WriteByte(0); // frame rate
    message.WriteByte(1); // one tenth of a second
    message.WriteByte(6); // width
    message.WriteByte(0); // noise
    message.WriteByte(left ? 60 : 255);
    message.WriteByte(left ? 210 : 170);
    message.WriteByte(left ? 255 : 60);
    message.WriteByte(210);
    message.WriteByte(0); // scroll speed
    message.End();
}

void SvenVRArm(CBasePlayer@ viewer, const Vector& in shoulder, const Vector& in target,
    const Vector& in outward, bool left)
{
    // Equal-length two-bone solution. The outside pole keeps the elbow stable.
    const float bone = 14.0f;
    Vector delta = target - shoulder;
    float reach = delta.Length();
    Vector direction = reach > 0.01f ? delta * (1.0f / reach) : Vector(0, 0, -1);
    if (reach > 27.9f) reach = 27.9f;
    if (reach < 0.5f) reach = 0.5f;
    Vector pole = outward + Vector(0, 0, -1);
    pole = pole - direction * DotProduct(pole, direction);
    if (pole.Length() < 0.01f)
    {
        pole = Vector(-outward.y, outward.x, 0);
        pole = pole - direction * DotProduct(pole, direction);
    }
    pole = pole.Normalize();
    float half = reach * 0.5f;
    Vector elbow = shoulder + direction * half + pole * sqrt(bone * bone - half * half);
    Vector wrist = shoulder + direction * reach;
    SvenVRBeam(viewer, shoulder, elbow, left);
    SvenVRBeam(viewer, elbow, wrist, left);
}

void SvenVRModelPose(CBasePlayer@ viewer, int nonce, int slot, int generation,
    int sequence, int mask, int yaw, bool relative, const Vector& in left, const Vector& in right)
{
    string payload = (relative ? "SVIK2 " : "SVIK1 ") + nonce + " " + slot + " " + generation + " " +
        sequence + " " + mask + " " + yaw + " " + int(left.x) + " " + int(left.y) + " " +
        int(left.z) + " " + int(right.x) + " " + int(right.y) + " " + int(right.z);
    NetworkMessage message(MSG_ONE_UNRELIABLE, NetworkMessages::TextMsg, viewer.edict());
    message.WriteByte(2); // console text, intercepted by an opted-in SvenVR client
    message.WriteString(payload);
    message.End();
}

void SvenVRPose(const CCommand@ args)
{
    CBasePlayer@ sender = g_ConCommandSystem.GetCurrentPlayer();
    if (sender is null || !sender.IsAlive() || g_svenVrSprite <= 0 || args.ArgC() != 10 || args[1] != "1")
        return;
    int slot = sender.entindex();
    if (slot <= 0 || uint(slot) >= g_svenVrNextPose.length() || g_Engine.time < g_svenVrNextPose[slot])
        return;
    g_svenVrNextPose[slot] = g_Engine.time + 0.075f;

    int mask, yaw;
    if (!SvenVRInt(args[2], 1, 3, mask) || !SvenVRInt(args[3], -180, 180, yaw))
        return;
    array<Vector> hands(2);
    for (int i = 0; i < 2; ++i)
    {
        int x, y, z;
        if (!SvenVRInt(args[4 + i*3], -80, 80, x) ||
            !SvenVRInt(args[5 + i*3], -80, 80, y) ||
            !SvenVRInt(args[6 + i*3], -55, 80, z))
            return;
        hands[i] = Vector(x, y, z);
        if ((mask & (1 << i)) != 0 && hands[i].Length() > 85.0f)
            return;
    }

    if (!g_svenVrAccepted[slot])
    {
        g_Game.AlertMessage(at_logged, "SvenVR accepted pose from slot %1\n", slot);
        g_svenVrAccepted[slot] = true;
    }
    int generation = g_EngineFuncs.GetPlayerUserId(sender.edict());
    g_svenVrSequence[slot] = (g_svenVrSequence[slot] + 1) & 32767;
    float angle = float(yaw) * 0.01745329252f;
    Vector right = Vector(sin(angle), -cos(angle), 0);
    Vector origin = sender.pev.origin;
    Vector neck = origin + Vector(0, 0, sender.pev.view_ofs.z - 4.0f);
    for (uint i = 1; i < g_svenVrViewers.length(); ++i)
    {
        CBasePlayer@ viewer = cast<CBasePlayer@>(g_svenVrViewers[i].GetEntity());
        if (viewer is null || viewer is sender || !viewer.IsConnected() ||
            (viewer.pev.origin - origin).Length() > 768.0f)
            continue;
        TraceResult trace;
        g_Utility.TraceLine(viewer.EyePosition(), neck, ignore_monsters, viewer.edict(), trace);
        if (trace.flFraction < 1.0f || trace.fStartSolid != 0)
            continue;
        if (g_svenVrNonce[i] != 0)
        {
            bool relative = g_svenVrRelative[i];
            Vector anchor = relative ? Vector(0, 0, 0) : origin;
            SvenVRModelPose(viewer, g_svenVrNonce[i], slot, generation, g_svenVrSequence[slot],
                mask, yaw, relative, anchor + hands[0], anchor + hands[1]);
        }
        else
        {
            if ((mask & 1) != 0)
                SvenVRArm(viewer, neck - right * 7.0f, origin + hands[0], right * -1.0f, true);
            if ((mask & 2) != 0)
                SvenVRArm(viewer, neck + right * 7.0f, origin + hands[1], right, false);
        }
        if (!g_svenVrReported[slot])
        {
            g_EngineFuncs.ClientPrintf(viewer, print_console, "SvenVR received remote hand pose\n");
            g_Game.AlertMessage(at_logged, "SvenVR pose from slot %1 to observer %2\n", slot, i);
            g_svenVrReported[slot] = true;
        }
    }
}
