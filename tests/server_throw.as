EHandle player;
int stepCount, phase;
array<EHandle> previous;
void PluginInit()
{
    g_Module.ScriptInfo.SetAuthor("Sven Co-op VR");
    g_Module.ScriptInfo.SetContactInfo("https://github.com/ObeseCatLord/Sven-Coop-VR");
}
void MapInit() { g_Scheduler.SetTimeout("ProbeThrow", 1.0f); }

void ProbeThrow()
{
    if (player) return;
    CBasePlayer@ bot = g_PlayerFuncs.CreateBot("SvenVR throw probe");
    if (bot is null) { g_Game.AlertMessage(at_logged, "THROW PROBE FAIL: no bot\n"); return; }
    if (!bot.IsAlive()) g_PlayerFuncs.RespawnPlayer(bot, true, true);
    bot.GiveNamedItem("weapon_handgrenade");
    CBasePlayerItem@ item = bot.HasNamedPlayerItem("weapon_handgrenade");
    if (item is null) { g_Game.AlertMessage(at_logged, "THROW PROBE FAIL: no grenade\n"); return; }
    bot.SwitchWeapon(item);
    g_EntityFuncs.SetOrigin(bot, Vector(-266, -112, -256 - bot.pev.view_ofs.z));
    player = EHandle(bot);
    stepCount = phase = 0;
    g_Scheduler.SetTimeout("ProbeCommand", .05f);
}

void ProbeCommand()
{
    if (!player) return;
    CBasePlayer@ bot = cast<CBasePlayer@>(player.GetEntity());
    CBasePlayerWeapon@ grenade = bot.HasNamedPlayerItem("weapon_handgrenade").GetWeaponPtr();
    uint16 buttons = stepCount >= 25 && stepCount < 40 ? 1 : 0;
    Vector angles = stepCount == 40 || (phase == 2 && stepCount == 39) ? Vector(-22.5f, 90 + phase * 10, 0) : g_vecZero;
    bot.pev.v_angle = angles;
    CBaseEntity@ entity = null;
    int ammo = bot.m_rgAmmo(grenade.m_iPrimaryAmmoType);
    if (stepCount == 40)
    {
        if (phase == 0)
            g_EntityFuncs.ShootTimed(bot.pev, bot.EyePosition() + Vector(0, -8, 0), g_vecZero, 60.f);
        if (phase == 4)
        {
            CBaseEntity@ blocker = g_EntityFuncs.CreateEntity("info_target");
            if (blocker is null)
            {
                g_Game.AlertMessage(at_logged, "THROW PROBE FAIL: could not place the test obstacle\n");
                return;
            }
            blocker.pev.solid = SOLID_BBOX;
            g_EntityFuncs.SetSize(blocker.pev, Vector(-4, -4, -4), Vector(4, 4, 4));
            g_EntityFuncs.SetOrigin(blocker, bot.EyePosition() + Vector(1, 30, 0));
        }
        previous.resize(0);
        while ((@entity = g_EntityFuncs.FindEntityByClassname(entity, "grenade")) !is null)
            if (entity.pev.owner is bot.edict()) previous.insertLast(EHandle(entity));
    }
    g_EngineFuncs.RunPlayerMove(bot.edict(), angles, 0, 0, 0, buttons, 0, 50);
    if (stepCount == 40)
    {
        int found = 0;
        EHandle fresh;
        bool expected = false;
        @entity = null;
        while ((@entity = g_EntityFuncs.FindEntityByClassname(entity, "grenade")) !is null)
        {
            if (entity.pev.owner !is bot.edict()) continue;
            bool prior = false;
            for (uint i = 0; i < previous.length(); ++i)
                if (previous[i].GetEntity() is entity) prior = true;
            if (prior) continue;
            ++found;
            fresh = EHandle(entity);
            Vector velocity = entity.pev.velocity - bot.pev.velocity;
            expected = phase == 0 ? (velocity - Vector(60, 105, 30)).Length() < .1f &&
                (entity.pev.origin - bot.EyePosition() - Vector(2, 12, 0)).Length() < .1f :
                abs(velocity.Length() - 700.f) < .1f;
            g_Game.AlertMessage(at_logged, "THROW FIXTURE: phase %1 velocity %2 %3 %4\n", phase, velocity.x, velocity.y, velocity.z);
        }
        if (found != 1 || !expected || bot.m_rgAmmo(grenade.m_iPrimaryAmmoType) != ammo - 1)
        {
            g_Game.AlertMessage(at_logged, "THROW PROBE FAIL: native trajectory or stock fallback in phase %1\n", phase);
            return;
        }
        g_EntityFuncs.Remove(fresh.GetEntity());
        if (++phase == 5)
        {
            g_Game.AlertMessage(at_logged, "THROW PROBE PASS: matching command, invalid encoding, stale/held command, expired grant, blocked hand\n");
            return;
        }
        stepCount = 0;
        g_Scheduler.SetTimeout("ProbeCommand", .05f);
        return;
    }
    ++stepCount;
    g_Scheduler.SetTimeout("ProbeCommand", .05f);
}
