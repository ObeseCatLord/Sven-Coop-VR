const string g_svenVrBeam = "sprites/laserbeam.spr";
const string g_svenVrBeamCache = "svenvr_internal_beam_cache";
array<EHandle> g_svenVrViewers;
array<int> g_svenVrNonce;
array<int> g_svenVrMode;
array<int> g_svenVrSequence;
array<int> g_svenVrGeneration;
array<float> g_svenVrNextPose;
array<float> g_svenVrNextCapability;
array<float> g_svenVrNextViewerReset;
array<float> g_svenVrNextUseCue;
array<bool> g_svenVrReported;
array<bool> g_svenVrAccepted;
int g_svenVrSprite = 0;
const float g_svenVrRelayInterval = 0.05f;
const float g_svenVrQueuedLifetime = 0.30f;
const float g_svenVrPoseInterval = 0.075f;
const float g_svenVrVisibilityInterval = 0.125f;
const float g_svenVrViewerResetInterval = 0.75f;
const float g_svenVrVisibleLifetime = 0.65f; // queued lifetime plus the viewer's 350 ms timeout
const uint g_svenVrViewerBudget = 896;
const uint g_svenVrBeamBudget = 32; // allowance per beam, including its message header
const uint8 g_svenVrRelayedPose = 1;
const uint8 g_svenVrResetPending = 2;
const int g_svenVrCompactMode = 10;
const int g_svenVrConfirmMode = 11;
const string g_svenVrPoseDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

class SvenVRPoseSample
{
    EHandle sender;
    uint serial = 0;
    float received;
    float positionAt = -1;
    Vector position;
    int mask, yaw, leftTwist, rightTwist, pitch, roll;
    bool extended, fullHead, wrists;
    int leftPitch, leftYaw, rightPitch, rightYaw;
    Vector left, right;
    string packed;
}

array<SvenVRPoseSample> g_svenVrSamples;
array<uint> g_svenVrDelivered;
array<float> g_svenVrVisibilityAt;
array<uint8> g_svenVrLifecycle;
array<uint> g_svenVrNextSender;
uint g_svenVrSerial = 0;
float g_svenVrLastSample = -1;
CScheduledFunction@ g_svenVrRelayTimer;


CClientCommand g_svenVrWatch("svenvrwatch", "Enable or disable SvenVR avatar poses", @SvenVRWatch);
CClientCommand g_svenVrPose("svenvrpose", "Submit a SvenVR hand pose", @SvenVRPose);

void PluginInit()
{
    g_Module.ScriptInfo.SetAuthor("Sven Co-op VR");
    g_Module.ScriptInfo.SetContactInfo("https://github.com/ObeseCatLord/Sven-Coop-VR");
    g_Hooks.RegisterHook(Hooks::Player::ClientDisconnect, @SvenVRDisconnect);
    g_Hooks.RegisterHook(Hooks::Player::PlayerKilled, @SvenVRKilled);
    g_Hooks.RegisterHook(Hooks::Player::PlayerSpawn, @SvenVRSpawn);
}

void MapInit()
{
    if (g_svenVrRelayTimer !is null && !g_svenVrRelayTimer.HasBeenRemoved())
        g_Scheduler.RemoveTimer(g_svenVrRelayTimer);
    @g_svenVrRelayTimer = null;
    SvenVRInitializeRelay();
    g_svenVrSprite = g_Game.PrecacheModel(g_svenVrBeam);
    // A stock entity outlives an AngelScript reload and keeps the model handle
    // scoped to this map. Looking up an unprecached model by name is fatal.
    CBaseEntity@ cache = g_EntityFuncs.CreateEntity("info_target", null, false);
    if (cache !is null)
    {
        cache.pev.targetname = g_svenVrBeamCache;
        cache.pev.effects |= EF_NODRAW;
        g_EntityFuncs.SetModel(cache, g_svenVrBeam);
    }
}

bool SvenVRHasBeamSprite()
{
    if (g_svenVrSprite > 0)
        return true;
    CBaseEntity@ cache = g_EntityFuncs.FindEntityByTargetname(null, g_svenVrBeamCache);
    if (cache !is null && cache.pev.classname == "info_target" && cache.pev.model == g_svenVrBeam &&
        (cache.pev.effects & EF_NODRAW) != 0)
        g_svenVrSprite = cache.pev.modelindex;
    return g_svenVrSprite > 0;
}

void SvenVRInitializeRelay()
{
    g_svenVrViewers.resize(0);
    g_svenVrNonce.resize(0);
    g_svenVrMode.resize(0);
    g_svenVrSequence.resize(0);
    g_svenVrGeneration.resize(0);
    g_svenVrNextPose.resize(0);
    g_svenVrNextCapability.resize(0);
    g_svenVrNextViewerReset.resize(0);
    g_svenVrNextUseCue.resize(0);
    g_svenVrReported.resize(0);
    g_svenVrAccepted.resize(0);
    g_svenVrViewers.resize(g_Engine.maxClients + 1);
    g_svenVrNonce.resize(g_Engine.maxClients + 1);
    g_svenVrMode.resize(g_Engine.maxClients + 1);
    g_svenVrSequence.resize(g_Engine.maxClients + 1);
    g_svenVrGeneration.resize(g_Engine.maxClients + 1);
    g_svenVrNextPose.resize(g_Engine.maxClients + 1);
    g_svenVrNextCapability.resize((g_Engine.maxClients + 1) * 3);
    g_svenVrNextViewerReset.resize(g_Engine.maxClients + 1);
    g_svenVrNextUseCue.resize(g_Engine.maxClients + 1);
    g_svenVrReported.resize(g_Engine.maxClients + 1);
    g_svenVrAccepted.resize(g_Engine.maxClients + 1);
    const uint slots = g_svenVrViewers.length();
    g_svenVrSamples = array<SvenVRPoseSample>(slots);
    g_svenVrDelivered = array<uint>(slots * slots, 0);
    g_svenVrVisibilityAt = array<float>(slots * slots, 0);
    g_svenVrLifecycle = array<uint8>(slots * slots, 0);
    g_svenVrNextSender = array<uint>(slots, 1);
    g_svenVrSerial = 0;
    g_svenVrLastSample = -1;
    if (g_svenVrRelayTimer is null || g_svenVrRelayTimer.HasBeenRemoved())
        @g_svenVrRelayTimer = g_Scheduler.SetInterval("SvenVRRelay", g_svenVrRelayInterval);
}

void SvenVRResetViewer(uint viewer, bool clearRelayed = true)
{
    const uint slots = g_svenVrViewers.length();
    for (uint slot = 1; slot < slots; ++slot)
    {
        g_svenVrDelivered[viewer * slots + slot] = 0;
        g_svenVrVisibilityAt[viewer * slots + slot] = 0;
        if (clearRelayed) g_svenVrLifecycle[viewer * slots + slot] = 0;
    }
    g_svenVrNextSender[viewer] = 1;
}

void SvenVRSetModelViewer(CBasePlayer@ player, int mode, int nonce)
{
    if (g_svenVrViewers.length() == 0)
        SvenVRInitializeRelay();
    int slot = player.entindex();
    if (slot <= 0 || uint(slot) >= g_svenVrViewers.length())
        return;
    bool alreadyViewing = g_svenVrViewers[slot].GetEntity() is player && g_svenVrNonce[slot] == nonce;
    if (mode == 9)
    {
        if (!alreadyViewing)
        {
            // A missing subscription stops all pose delivery until the viewer re-enrolls.
            if (g_Engine.time >= g_svenVrNextViewerReset[slot])
            {
                g_svenVrNextViewerReset[slot] = g_Engine.time + g_svenVrViewerResetInterval;
                SvenVRText(player, "SVIS " + nonce, true);
            }
        }
        else if (g_svenVrMode[slot] == g_svenVrConfirmMode) SvenVRText(player, "SVIA " + nonce);
        return;
    }
    if (!alreadyViewing || g_svenVrMode[slot] != mode)
        SvenVRResetViewer(slot, !alreadyViewing);
    g_svenVrViewers[slot] = EHandle(player);
    g_svenVrNonce[slot] = nonce;
    g_svenVrMode[slot] = mode;
    if (!alreadyViewing)
        g_EngineFuncs.ClientPrintf(player, print_console, "SvenVR model IK viewing enabled\n");
    if (mode == g_svenVrConfirmMode) SvenVRText(player, "SVIA " + nonce);
}

void SvenVRWatch(const CCommand@ args)
{
    SvenVRWatchFor(g_ConCommandSystem.GetCurrentPlayer(), args);
}

void SvenVRWatchFor(CBasePlayer@ player, const CCommand@ args)
{
    if (player is null || args.ArgC() < 2)
        return;
    int mode, nonce;
    if (args.ArgC() == 3 && SvenVRInt(args[1], 2, g_svenVrConfirmMode, mode) &&
        SvenVRInt(args[2], 10000, 99999, nonce))
    {
        SvenVRSetModelViewer(player, mode, nonce);
        return;
    }
    if (args.ArgC() != 2)
        return;
    int slot = player.entindex();
    if (slot <= 0 || slot > g_Engine.maxClients)
        return;
    if (args[1] == "1")
    {
        if (!SvenVRHasBeamSprite())
        {
            g_EngineFuncs.ClientPrintf(player, print_console, "SvenVR hand overlays require a map change after installing the plugin\n");
            return;
        }
        if (g_svenVrViewers.length() == 0)
            SvenVRInitializeRelay();
        SvenVRResetViewer(slot);
        g_svenVrViewers[slot] = EHandle(player);
        g_svenVrNonce[slot] = 0;
        g_svenVrMode[slot] = 1;
        g_EngineFuncs.ClientPrintf(player, print_console, "SvenVR watching enabled\n");
    }
    else if (args[1] == "0" && uint(slot) < g_svenVrViewers.length())
        g_svenVrViewers[slot] = EHandle();
}

bool SvenVRInt(const string& in value, int low, int high, int& out number)
{
    if (value.Length() == 0 || value.Length() > 5)
        return false;
    number = atoi(value);
    return number >= low && number <= high && value == ("" + number);
}

void SvenVRBeam(CBasePlayer@ viewer, const Vector& in from, const Vector& in to, bool left, int life = 1)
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
    message.WriteByte(life); // tenths of a second
    message.WriteByte(6); // width
    message.WriteByte(0); // noise
    message.WriteByte(left ? 60 : 255);
    message.WriteByte(left ? 210 : 170);
    message.WriteByte(left ? 255 : 60);
    message.WriteByte(210);
    message.WriteByte(0); // scroll speed
    message.End();
}

void SvenVRUseCue(CBasePlayer@ player, int slot)
{
    if (g_Engine.time < g_svenVrNextUseCue[slot] || !SvenVRHasBeamSprite())
        return;
    g_svenVrNextUseCue[slot] = g_Engine.time + 0.15f;
    Vector start = player.EyePosition();
    Vector angles = player.pev.v_angle;
    if (!(abs(angles.x) <= 360 && abs(angles.y) <= 360 && abs(angles.z) <= 360))
        return;
    Vector forward, right, up;
    g_EngineFuncs.AngleVectors(angles, forward, right, up);
    TraceResult trace;
    g_Utility.TraceLine(start, start + forward * 64, dont_ignore_monsters, dont_ignore_glass, player.edict(), trace);
    if (trace.fStartSolid != 0 || trace.flFraction >= 1 || trace.pHit is null)
        return;
    CBaseEntity@ target = g_EntityFuncs.Instance(trace.pHit);
    if (target is null || (target.ObjectCaps() & (FCAP_IMPULSE_USE | FCAP_CONTINUOUS_USE | FCAP_ONOFF_USE)) == 0)
        return;
    // Lift the cue away from the collision surface so it remains visible at oblique angles.
    Vector point = trace.vecEndPos + trace.vecPlaneNormal;
    Vector tangent = CrossProduct(up, trace.vecPlaneNormal);
    if (tangent.Length() < 0.1f) tangent = CrossProduct(right, trace.vecPlaneNormal);
    tangent = tangent.Normalize();
    Vector bitangent = CrossProduct(trace.vecPlaneNormal, tangent);
    SvenVRBeam(player, point - tangent * 2, point + tangent * 2, true, 2);
    SvenVRBeam(player, point - bitangent * 2, point + bitangent * 2, true, 2);
}

// Cover a full budget rotation plus scheduling jitter, capped at the
// queued pose lifetime so the optional stock beams do not leave long trails.
int SvenVRBeamLife(uint senders)
{
    const uint perTick = g_svenVrViewerBudget / (4 * g_svenVrBeamBudget);
    const uint ticks = (senders + perTick - 1) / perTick;
    return ticks <= 1 ? 1 : (ticks <= 3 ? 2 : 3);
}

void SvenVRArm(CBasePlayer@ viewer, const Vector& in shoulder, const Vector& in target,
    const Vector& in outward, bool left, int life)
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
    SvenVRBeam(viewer, shoulder, elbow, left, life);
    SvenVRBeam(viewer, elbow, wrist, left, life);
}

void SvenVRText(CBasePlayer@ recipient, const string& in payload, bool reliable = false)
{
    NetworkMessage message(reliable ? MSG_ONE : MSG_ONE_UNRELIABLE, NetworkMessages::TextMsg, recipient.edict());
    message.WriteByte(2);
    message.WriteString(payload);
    message.End();
}

int SvenVRResetDeliveredPose(CBasePlayer@ viewer, uint viewerSlot, uint senderSlot, uint delivery,
    int remaining = int(g_svenVrViewerBudget))
{
    if (g_svenVrMode[viewerSlot] < 7 || (g_svenVrLifecycle[delivery] & g_svenVrResetPending) == 0 ||
        viewer is null || !viewer.IsConnected())
        return remaining;
    string payload = "SVIZ " + g_svenVrNonce[viewerSlot] + " " + senderSlot + " " +
        g_svenVrGeneration[senderSlot] + " " + g_svenVrSequence[senderSlot];
    remaining = SvenVRBudgetAfter(remaining, payload.Length() + 4);
    if (remaining < 0) return remaining;
    SvenVRText(viewer, payload, true);
    g_svenVrLifecycle[delivery] = g_svenVrRelayedPose;
    return remaining;
}

void SvenVRClearPose(int slot)
{
    uint slots = g_svenVrViewers.length();
    if (slot <= 0 || uint(slot) >= slots || g_svenVrSamples[slot].serial == 0)
        return;

    g_svenVrSamples[slot].serial = 0;
    g_svenVrSamples[slot].sender = EHandle();
    g_svenVrNextPose[slot] = 0;
    g_svenVrSequence[slot] = (g_svenVrSequence[slot] + 1) & 32767;
    for (uint i = 1; i < slots; ++i)
    {
        const uint delivery = i * slots + slot;
        if ((g_svenVrLifecycle[delivery] & g_svenVrResetPending) != 0)
            SvenVRResetDeliveredPose(cast<CBasePlayer@>(g_svenVrViewers[i].GetEntity()), i, uint(slot), delivery);
    }
}

HookReturnCode SvenVRKilled(CBasePlayer@ player, CBaseEntity@ attacker, int gib)
{
    if (player !is null) SvenVRClearPose(player.entindex());
    return HOOK_CONTINUE;
}

HookReturnCode SvenVRSpawn(CBasePlayer@ player)
{
    if (player !is null) SvenVRClearPose(player.entindex());
    return HOOK_CONTINUE;
}

void SvenVRCheckPosition(CBasePlayer@ sender, int slot)
{
    SvenVRPoseSample@ sample = g_svenVrSamples[slot];
    if (sample.serial == 0 || sample.positionAt < 0 || g_Engine.time - sample.received > g_svenVrVisibleLifetime)
        return;
    Vector origin = sender.pev.origin;
    Vector delta = origin - sample.position;
    // Allow ordinary movement between scans, including fast movement on custom maps.
    float distance = 128.0f + 2000.0f * (g_Engine.time - sample.positionAt);
    if (DotProduct(delta, delta) > distance * distance)
        SvenVRClearPose(slot);
    else
    {
        sample.position = origin;
        sample.positionAt = g_Engine.time;
    }
}

HookReturnCode SvenVRDisconnect(CBasePlayer@ player)
{
    if (player is null)
        return HOOK_CONTINUE;
    int slot = player.entindex();
    const uint slots = g_svenVrViewers.length();
    if (slot <= 0 || uint(slot) >= slots)
        return HOOK_CONTINUE;

    g_svenVrViewers[slot] = EHandle();
    int generation = g_svenVrGeneration[slot];
    if (generation > 0)
    {
        for (uint i = 1; i < slots; ++i)
        {
            const uint delivery = i * slots + slot;
            bool sawPose = (g_svenVrLifecycle[delivery] & g_svenVrRelayedPose) != 0;
            g_svenVrLifecycle[delivery] = 0;
            if (g_svenVrMode[i] < 6 || !sawPose)
                continue;
            CBasePlayer@ viewer = cast<CBasePlayer@>(g_svenVrViewers[i].GetEntity());
            if (viewer !is null && viewer.IsConnected())
                SvenVRText(viewer, "SVIR " + g_svenVrNonce[i] + " " + slot + " " + generation, true);
        }
    }
    g_svenVrSamples[slot].serial = 0;
    SvenVRResetViewer(slot);
    g_svenVrGeneration[slot] = 0;
    g_svenVrSequence[slot] = 0;
    g_svenVrNextPose[slot] = 0;
    g_svenVrNextViewerReset[slot] = 0;
    g_svenVrNextUseCue[slot] = 0;
    for (int i = 0; i < 3; ++i)
        g_svenVrNextCapability[slot * 3 + i] = 0;
    g_svenVrReported[slot] = false;
    g_svenVrAccepted[slot] = false;
    return HOOK_CONTINUE;
}

string SvenVRModelPayload(int nonce, int slot, int generation,
    int sequence, int mask, int yaw, int version, const Vector& in left, const Vector& in right,
    int leftTwist, int rightTwist, int pitch, int roll,
    int leftPitch = 0, int leftYaw = 0, int rightPitch = 0, int rightYaw = 0)
{
    string payload = "SVIK" + version + " " + nonce + " " + slot + " " + generation + " " +
        sequence + " " + mask + " " + yaw + " " + int(left.x) + " " + int(left.y) + " " +
        int(left.z) + " " + int(right.x) + " " + int(right.y) + " " + int(right.z);
    if (version >= 3)
        payload += " " + leftTwist + " " + rightTwist;
    if (version >= 4)
        payload += " " + pitch + " " + roll;
    if (version == 5)
        payload += " " + leftPitch + " " + leftYaw + " " + rightPitch + " " + rightYaw;
    return payload;
}

string SvenVRPoseDigits(uint value, uint digits)
{
    string encoded;
    for (int bit = int(digits - 1) * 6; bit >= 0; bit -= 6)
        encoded += g_svenVrPoseDigits.SubString((value >> bit) & 63, 1);
    return encoded;
}

string SvenVRCompactPayload(int nonce, uint slot, int generation, int sequence, SvenVRPoseSample@ sample)
{
    if (sample.packed.Length() == 0)
    {
        string packed = SvenVRPoseDigits(slot - 1, 1) + SvenVRPoseDigits(uint(generation), 6) +
            SvenVRPoseDigits(uint(sequence), 3) + SvenVRPoseDigits(uint(sample.mask), 1);
        array<int> relative = {
            sample.yaw, int(sample.left.x), int(sample.left.y), int(sample.left.z),
            int(sample.right.x), int(sample.right.y), int(sample.right.z),
            sample.leftTwist, sample.rightTwist, sample.pitch, sample.roll,
            sample.leftPitch, sample.leftYaw, sample.rightPitch, sample.rightYaw
        };
        for (uint field = 0; field < relative.length(); ++field)
            packed += SvenVRPoseDigits(uint(relative[field] + 180), 2);
        sample.packed = packed;
    }
    return "SVIB " + SvenVRPoseDigits(uint(nonce), 3) + sample.packed;
}

uint SvenVRNextSlot(uint slot, uint slots)
{
    return slot + 1 < slots ? slot + 1 : 1;
}

int SvenVRBudgetAfter(uint remaining, uint cost)
{
    return cost > remaining ? -1 : int(remaining - cost);
}

void SvenVRRelay()
{
    const float now = g_Engine.time;
    if (g_svenVrLastSample < 0 || now - g_svenVrLastSample > g_svenVrVisibleLifetime)
        return;
    const uint slots = g_svenVrViewers.length();
    uint senders = 0;
    for (uint slot = 1; slot < slots; ++slot)
    {
        SvenVRPoseSample@ queuedSample = g_svenVrSamples[slot];
        CBasePlayer@ sender = cast<CBasePlayer@>(queuedSample.sender.GetEntity());
        if (sender !is null && sender.IsAlive())
        {
            SvenVRCheckPosition(sender, slot);
            if (queuedSample.serial != 0 && now - queuedSample.received <= g_svenVrQueuedLifetime)
                ++senders;
        }
    }
    for (uint i = 1; i < slots; ++i)
    {
        CBasePlayer@ viewer = cast<CBasePlayer@>(g_svenVrViewers[i].GetEntity());
        if (viewer is null || !viewer.IsConnected())
            continue;
        int remaining = int(g_svenVrViewerBudget);
        uint slot = g_svenVrNextSender[i];
        for (uint visited = 1; visited < slots; ++visited, slot = SvenVRNextSlot(slot, slots))
        {
            if (slot == i)
                continue;
            SvenVRPoseSample@ sample = g_svenVrSamples[slot];
            uint delivered = i * slots + slot;
            float age = now - sample.received;
            if (sample.serial == 0 || age > g_svenVrVisibleLifetime)
                continue;
            bool queued = age <= g_svenVrQueuedLifetime;
            bool alreadyChecked = sample.serial == g_svenVrDelivered[delivered];
            int mode = g_svenVrMode[i];
            // A delivered pose can still be on screen after the sender stops updating.
            bool recheck = (alreadyChecked || !queued) && mode >= 7 &&
                (g_svenVrLifecycle[delivered] & g_svenVrResetPending) != 0;
            if (!queued && !recheck)
                continue;
            float checkAt = g_svenVrVisibilityAt[delivered];
            if ((alreadyChecked || recheck) && (checkAt == 0 || now < checkAt))
                continue;
            CBasePlayer@ sender = cast<CBasePlayer@>(sample.sender.GetEntity());
            if (sender is null || !sender.IsAlive() || (sample.mask == 0 && mode < 5))
                continue;

            Vector origin = sender.pev.origin;
            Vector separation = viewer.pev.origin - origin;
            bool inRange = DotProduct(separation, separation) <= 768.0f * 768.0f;
            Vector neck = origin + Vector(0, 0, sender.pev.view_ofs.z - 4.0f);
            TraceResult trace;
            IGNORE_GLASS glass = g_svenVrNonce[i] != 0 ? ignore_glass : dont_ignore_glass;
            if (inRange) g_Utility.TraceLine(viewer.EyePosition(), neck, ignore_monsters, glass, viewer.edict(), trace);
            if (!inRange || trace.flFraction < 1.0f || trace.fStartSolid != 0)
            {
                // Fence off the hidden sample for a viewer who already saw IK.
                // A viewer without active IK may still receive an eligible pose
                // when a door opens or they move into range.
                int afterReset = SvenVRResetDeliveredPose(viewer, i, slot, delivered, remaining);
                if (afterReset < 0) break;
                bool reset = afterReset < remaining;
                remaining = afterReset;
                if (reset || inRange)
                {
                    g_svenVrDelivered[delivered] = sample.serial;
                    g_svenVrVisibilityAt[delivered] = reset ? 0.0f : now + 0.075f;
                }
                continue;
            }

            if (recheck)
            {
                // A visibility check must never refresh the age of an old pose.
                g_svenVrVisibilityAt[delivered] = now + g_svenVrVisibilityInterval;
                continue;
            }

            if (g_svenVrNonce[i] != 0)
            {
                int version = 2;
                if (mode == 2) version = 1;
                else if (mode >= 8 && sample.wrists) version = 5;
                else if (mode >= 5 && sample.fullHead) version = 4;
                else if (mode >= 4 && sample.extended) version = 3;
                Vector anchor = version == 1 ? origin : Vector(0, 0, 0);
                string payload;
                if (mode >= g_svenVrCompactMode && version == 5 && slot <= 64)
                    payload = SvenVRCompactPayload(g_svenVrNonce[i], slot, g_svenVrGeneration[slot],
                        g_svenVrSequence[slot], sample);
                else
                    payload = SvenVRModelPayload(g_svenVrNonce[i], slot, g_svenVrGeneration[slot],
                        g_svenVrSequence[slot], sample.mask, sample.yaw, version, anchor + sample.left,
                        anchor + sample.right, sample.leftTwist, sample.rightTwist, sample.pitch, sample.roll,
                        sample.leftPitch, sample.leftYaw, sample.rightPitch, sample.rightYaw);
                // Header, destination, and C string terminator.
                remaining = SvenVRBudgetAfter(remaining, payload.Length() + 4);
                if (remaining < 0) break;
                SvenVRText(viewer, payload);
                // Only an actual send may need a reliable reset.
                g_svenVrLifecycle[delivered] = g_svenVrRelayedPose | g_svenVrResetPending;
            }
            else if (g_svenVrSprite > 0)
            {
                bool left = (sample.mask & 1) != 0, right = (sample.mask & 2) != 0;
                remaining = SvenVRBudgetAfter(remaining,
                    2 * g_svenVrBeamBudget * ((left ? 1 : 0) + (right ? 1 : 0)));
                if (remaining < 0) break;
                const int life = SvenVRBeamLife(senders);
                float angle = float(sample.yaw) * 0.01745329252f;
                Vector outward = Vector(sin(angle), -cos(angle), 0);
                if (left)
                    SvenVRArm(viewer, neck - outward * 7.0f, origin + sample.left, outward * -1.0f, true, life);
                if (right)
                    SvenVRArm(viewer, neck + outward * 7.0f, origin + sample.right, outward, false, life);
            }
            else continue;
            g_svenVrDelivered[delivered] = sample.serial;
            g_svenVrVisibilityAt[delivered] = mode >= 7 ? now + g_svenVrVisibilityInterval : 0.0f;
            if (!g_svenVrReported[slot])
            {
                g_EngineFuncs.ClientPrintf(viewer, print_console, "SvenVR received remote hand pose\n");
                g_Game.AlertMessage(at_logged, "SvenVR pose from slot %1 to observer %2\n", slot, i);
                g_svenVrReported[slot] = true;
            }
        }
        // Start with the first deferred sender. Rotate even when the roster fits.
        g_svenVrNextSender[i] = slot == g_svenVrNextSender[i] ? SvenVRNextSlot(slot, slots) : slot;
    }
}

void SvenVRSendCapability(CBasePlayer@ sender, int slot, int version)
{
    const int index = slot * 3 + version - 2;
    if (g_Engine.time < g_svenVrNextCapability[index])
        return;
    g_svenVrNextCapability[index] = g_Engine.time + 0.75f;
    // The current reply confirms all three capabilities. A lost reply must not drop wrist tracking.
    SvenVRText(sender, "SVCP" + version, version == 4);
}

void SvenVRPose(const CCommand@ args)
{
    SvenVRReceivePose(g_ConCommandSystem.GetCurrentPlayer(), args);
}

void SvenVRReceivePose(CBasePlayer@ sender, const CCommand@ args)
{
    int argc = args.ArgC();
    if (sender is null || !sender.IsAlive() || argc < 2)
        return;
    // A live plugin reload does not call MapInit. Model poses need no precache.
    if (g_svenVrViewers.length() == 0)
        SvenVRInitializeRelay();
    int slot = sender.entindex();
    if (slot <= 0 || uint(slot) >= g_svenVrNextPose.length())
        return;
    if (args[1] == "0")
    {
        if (argc == 2)
            SvenVRSendCapability(sender, slot, 2);
        else if (argc == 3 && (args[2] == "3" || args[2] == "4"))
            SvenVRSendCapability(sender, slot, atoi(args[2]));
        return;
    }
    if (argc == 2 && args[1] == "stop")
    {
        SvenVRPoseSample@ sample = g_svenVrSamples[slot];
        bool hasSample = sample.serial != 0 && sample.sender.GetEntity() is sender;
        if (hasSample && g_Engine.time - sample.received <= g_svenVrVisibleLifetime)
            SvenVRClearPose(slot);
        // The reliable stop can reach the server ahead of a queued pose.
        // Fence the current packet even if the first pose has yet to arrive
        // or the last pose has expired. A retry after clearing does not rearm it.
        if (hasSample || g_svenVrGeneration[slot] == 0)
            g_svenVrNextPose[slot] = g_Engine.time + g_svenVrPoseInterval;
        return;
    }
    if (argc == 2 && args[1] == "cue")
    {
        SvenVRUseCue(sender, slot);
        return;
    }
    bool wrists = argc == 18 && args[1] == "4";
    bool fullHead = wrists || (argc == 14 && args[1] == "3");
    bool extended = fullHead || (argc == 12 && args[1] == "2");
    if ((!extended && (argc != 10 || args[1] != "1")) || g_Engine.time < g_svenVrNextPose[slot])
        return;
    g_svenVrNextPose[slot] = g_Engine.time + g_svenVrPoseInterval;

    int mask, yaw, leftTwist = 0, rightTwist = 0, pitch = 0, roll = 0;
    if (!SvenVRInt(args[2], fullHead ? 0 : 1, 3, mask) || !SvenVRInt(args[3], -180, 180, yaw))
        return;
    if (extended && (!SvenVRInt(args[10], -180, 180, leftTwist) ||
                     !SvenVRInt(args[11], -180, 180, rightTwist)))
        return;
    if (fullHead && (!SvenVRInt(args[12], -90, 90, pitch) || !SvenVRInt(args[13], -180, 180, roll)))
        return;
    int leftPitch = 0, leftYaw = 0, rightPitch = 0, rightYaw = 0;
    if (wrists && (!SvenVRInt(args[14], -90, 90, leftPitch) || !SvenVRInt(args[15], -180, 180, leftYaw) ||
                   !SvenVRInt(args[16], -90, 90, rightPitch) || !SvenVRInt(args[17], -180, 180, rightYaw)))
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

    int generation = g_EngineFuncs.GetPlayerUserId(sender.edict());
    if (generation <= 0)
        return;
    if (g_svenVrGeneration[slot] == generation) SvenVRCheckPosition(sender, slot);
    g_svenVrNextPose[slot] = g_Engine.time + g_svenVrPoseInterval;
    if (!g_svenVrAccepted[slot])
    {
        g_Game.AlertMessage(at_logged, "SvenVR accepted pose from slot %1\n", slot);
        g_svenVrAccepted[slot] = true;
    }
    g_svenVrGeneration[slot] = generation;
    g_svenVrSequence[slot] = (g_svenVrSequence[slot] + 1) & 32767;
    SvenVRPoseSample@ sample = g_svenVrSamples[slot];
    sample.sender = EHandle(sender);
    sample.packed = "";
    if (++g_svenVrSerial == 0) ++g_svenVrSerial;
    sample.serial = g_svenVrSerial;
    sample.received = g_svenVrLastSample = g_Engine.time;
    sample.position = sender.pev.origin;
    sample.positionAt = g_Engine.time;
    sample.mask = mask;
    sample.yaw = yaw;
    sample.left = hands[0];
    sample.right = hands[1];
    sample.leftTwist = leftTwist;
    sample.rightTwist = rightTwist;
    sample.pitch = pitch;
    sample.roll = roll;
    sample.extended = extended;
    sample.fullHead = fullHead;
    sample.wrists = wrists;
    sample.leftPitch = leftPitch;
    sample.leftYaw = leftYaw;
    sample.rightPitch = rightPitch;
    sample.rightYaw = rightYaw;
}
