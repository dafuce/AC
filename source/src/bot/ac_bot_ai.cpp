//
// C++ Implementation: ac_bot_ai
//
// Description: The AI part of the bot for ac is here(navigation, shooting etc)
//
//
// Author:  <rickhelmus@gmail.com>
//


#include "cube.h"
#include "bot.h"

void CACBot::CacheCTFOutboundRoute()
{
    if(m_bCTFOutboundRouteSaved || m_bCalculatingAStarPath || m_AStarNodeList.Empty() ||
       !m_pCTFOutboundStart || !m_pCTFOutboundGoal || m_pCurrentGoalWaypoint != m_pCTFOutboundGoal)
        return;

    m_CTFOutboundRoute.DeleteAllNodes();
    waypoint_s *pLast = m_pCTFOutboundStart;
    m_CTFOutboundRoute.AddNode(pLast);

    TLinkedList<waypoint_s *>::node_s *p = m_AStarNodeList.GetFirst();
    while(p)
    {
        if(p->Entry != pLast)
        {
            m_CTFOutboundRoute.AddNode(p->Entry);
            pLast = p->Entry;
        }
        p = p->next;
    }

    if(pLast != m_pCTFOutboundGoal)
        m_CTFOutboundRoute.AddNode(m_pCTFOutboundGoal);

    m_bCTFOutboundRouteSaved = m_CTFOutboundRoute.NodeCount() > 1;
    if(m_bCTFOutboundRouteSaved)
        LogDecision("CTF-ROUTECACHE", "saved %d waypoints for the return route", m_CTFOutboundRoute.NodeCount());
}

bool CACBot::HandleCTFObjectives()
{
    if(!m_ctf || !m_pMyEnt || !team_isactive(m_pMyEnt->team)) return false;

    int ownteam = team_base(m_pMyEnt->team);
    flaginfo &ownflag = flaginfos[ownteam];
    flaginfo &enemyflag = flaginfos[team_opposite(ownteam)];
    vec goal;
    bool carrying = enemyflag.actor == m_pMyEnt;

    if(ownflag.state == CTFF_DROPPED)
    {
        goal = ownflag.pos; // Recover own flag dropped
    }
    else if(carrying)
    {
        goal = vec(ownflag.flagent->x, ownflag.flagent->y, ownflag.flagent->z);
    }
    else if(enemyflag.state == CTFF_DROPPED || enemyflag.state == CTFF_INBASE)
    {
		goal = enemyflag.pos; // Capture enemy flag dropped or in base
    }
    else if(ownflag.state == CTFF_STOLEN && ownflag.actor)
    {
        goal = enemyflag.pos; // Our flag is carried away, its carrier is heading to the enemy base
    }
    else
    {
        return false;
    }

    if(OUTBORD(int(goal.x), int(goal.y)))
    {
        m_pMyEnt->move = 0;
        return false;
    }
    vec approachGoal(goal.x, goal.y, S(int(goal.x), int(goal.y))->floor + m_pMyEnt->eyeheight);
    if(enemyflag.actor == m_pMyEnt && GetDistance(approachGoal) < 2.5f)
    {
        ResetWaypointVars();
        m_pMyEnt->enemy = NULL;
        m_pTargetEnt = NULL;
        m_vGoal = goal;
        m_pMyEnt->move = m_pMyEnt->strafe = 0;
        return true;
    }

    if(GetDistance(approachGoal) <= 45.0f && IsReachable(approachGoal, 1.0f))
    {
        if(m_pCurrentWaypoint || m_pCurrentGoalWaypoint) ResetWaypointVars();
        m_vGoal = goal;
        m_pMyEnt->pitch = 0;
        AimToVec(approachGoal);
        m_pMyEnt->move = 1;
        m_pMyEnt->strafe = 0;
        return true;
    }

    if(carrying && m_bCTFOutboundRouteSaved && m_pCTFOutboundStart && m_pCTFOutboundGoal &&
       m_CTFOutboundRoute.NodeCount() > 1 &&
       GetDistance(m_pCTFOutboundGoal->pNode->v_origin) <= 8.0f &&
       IsVisible(m_pCTFOutboundGoal->pNode->v_origin))
    {
        waypoint_s *pReturnStart = m_pCTFOutboundStart;
        waypoint_s *pReturnGoal = m_pCTFOutboundGoal;
        ResetWaypointVars();
        SetCurrentWaypoint(pReturnGoal);
        SetCurrentGoalWaypoint(pReturnStart);
        for(TLinkedList<waypoint_s *>::node_s *p = m_CTFOutboundRoute.GetLast(); p; p = p->prev)
            m_AStarNodeList.AddNode(p->Entry);

        m_CTFOutboundRoute.DeleteAllNodes();
        m_pCTFOutboundStart = m_pCTFOutboundGoal = NULL;
        m_bCTFOutboundRouteSaved = false;
        m_vGoal = goal;
        LogDecision("CTF-RETURN-CACHED", "reversing the outbound route to the own flag base");
    }

    if(m_pCurrentGoalWaypoint && m_pCurrentWaypoint && m_vGoal == goal)
    {
        m_pMyEnt->enemy = NULL;
        m_pTargetEnt = NULL;
        m_pMyEnt->pitch = 0;
        bool bHeadingToGoal = HeadToGoal();
        if(!carrying && ownflag.state != CTFF_DROPPED)
            CacheCTFOutboundRoute();
        if(bHeadingToGoal)
        {
            if(!m_bCalculatingAStarPath && m_iWaypointHeadPauseTime < lastmillis)
                m_pMyEnt->move = 1;
            return true;
        }

        // Route no longer usable (e.g. a reversed cached route): replan from the nearest waypoints right away
        ResetWaypointVars();
        m_iLookForWaypointTime = 0;
    }

    if(m_iLookForWaypointTime > lastmillis) return false;
    waypoint_s *current = m_pCurrentWaypoint && CurrentWPIsValid() ? m_pCurrentWaypoint : NULL;
    if(!current) current = GetNearestWaypoint(15.0f);
    if(!current) current = GetNearestWaypoint(40.0f);
    if(!current) current = GetNearestWaypoint(80.0f);
    if(!current) current = GetNearestWaypoint(160.0f);
#ifdef WP_FLOOD
    if(!current) current = GetNearestFloodWP(40.0f);
    if(!current) current = GetNearestFloodWP(80.0f);
    if(!current) current = GetNearestFloodWP(160.0f);
    if(!current) current = GetNearestFloodWP(m_pMyEnt->o, 160.0f, true);
#endif

    waypoint_s *target = GetNearestWaypoint(approachGoal, 40.0f);
#ifdef WP_FLOOD
    if(!target) target = GetNearestFloodWP(approachGoal, 80.0f);
    if(!target) target = GetNearestFloodWP(approachGoal, 160.0f);
#endif
    if(!current || !target)
    {
        LogDecision("CTF-NOWP", "no waypoint: current=%d target=%d goal=(%.0f,%.0f,%.0f) own=%d enemy=%d", current ? 1 : 0, target ? 1 : 0,
                    goal.x, goal.y, goal.z, ownflag.state, enemyflag.state);
        m_pMyEnt->move = 0;
        m_iLookForWaypointTime = lastmillis + 250;
        return false;
    }

    m_pMyEnt->enemy = NULL;
    m_pTargetEnt = NULL;
    m_vGoal = goal;

    if(m_pCurrentGoalWaypoint != target)
    {
        LogDecision("CTF-NEWROUTE", "goal=(%.0f,%.0f,%.0f) currentWP=(%.0f,%.0f,%.0f) targetWP=(%.0f,%.0f,%.0f) carrying=%d",
                    goal.x, goal.y, goal.z, current->pNode->v_origin.x, current->pNode->v_origin.y, current->pNode->v_origin.z,
                    target->pNode->v_origin.x, target->pNode->v_origin.y, target->pNode->v_origin.z,
                    enemyflag.actor == m_pMyEnt ? 1 : 0);
        ResetWaypointVars();
        SetCurrentWaypoint(current);
        SetCurrentGoalWaypoint(target);
        m_CTFOutboundRoute.DeleteAllNodes();
        m_pCTFOutboundStart = m_pCTFOutboundGoal = NULL;
        m_bCTFOutboundRouteSaved = false;
        if(!carrying && ownflag.state != CTFF_DROPPED)
        {
            m_pCTFOutboundStart = current;
            m_pCTFOutboundGoal = target;
        }
    }

    m_pMyEnt->pitch = 0;
    bool bHeadingToGoal = HeadToGoal();
    if(!carrying && ownflag.state != CTFF_DROPPED)
        CacheCTFOutboundRoute();
    if(bHeadingToGoal)
    {
        if(!m_bCalculatingAStarPath && m_iWaypointHeadPauseTime < lastmillis)
            m_pMyEnt->move = 1;
        return true;
    }

    ResetWaypointVars();
    m_iLookForWaypointTime = lastmillis + 250;
    LogDecision("CTF-ROUTEFAIL", "HeadToGoal false (arrived or path failed), dist to goal=%.1f", GetDistance(goal));
    return false;
}

playerent *CACBot::GetCTFEnemy()
{
    if(!m_ctf || !m_pMyEnt || !team_isactive(m_pMyEnt->team)) return NULL;

    flaginfo &ownflag = flaginfos[team_base(m_pMyEnt->team)];
    playerent *carrier = ownflag.state == CTFF_STOLEN ? ownflag.actor : NULL;
    if(carrier && carrier->state == CS_ALIVE && !isteam(carrier->team, m_pMyEnt->team) && IsVisible(carrier)) return carrier;
    return NULL;
}

weaponinfo_s WeaponInfoTable[MAX_WEAPONS] =
{
    // DD: desired distance
    // FD: fire distance
    // mA: min desired Ammo
    // ---- Type : -- minDD -- maxDD -- minFD -- maxFD -- mA
    { TYPE_MELEE,      0.0f,    5.0f,   0.0f,    3.5f,   0 }, // KNIFE
    { TYPE_NORMAL,     3.5f,   15.0f,   3.0f,   60.0f,   6 }, // PISTOL
    { TYPE_SNIPER,    15.0f,   80.0f,   3.0f,  180.0f,   2 }, // CARBINE    // min and max FD just guesstimates for now
    { TYPE_SHOTGUN,    0.0f,   15.0f,   0.0f,   50.0f,   3 }, // SHOTGUN
    { TYPE_AUTO,       0.0f,   25.0f,   3.0f,   60.0f,  10 }, // SUBGUN
    { TYPE_SNIPER,    10.0f,  125.0f,   3.0f,  200.0f,   3 }, // SNIPER
    { TYPE_AUTO,      20.0f,   80.0f,   3.0f,  150.0f,   6 }, // ASSAULT
    { TYPE_GRENADE,    5.0f,   30.0f,   3.0f,   50.0f,   1 }, // GRENADE
    { TYPE_AUTO,       0.0f,   50.0f,   3.0f,   50.0f,   0 }  // AKIMBO
};

// Code of CACBot - Start

bool CACBot::ChoosePreferredWeapon()
{
    short bestWeapon = m_pMyEnt->gunselect;
    short bestWeaponScore = 0;

    short sWeaponScore;
    float flDist = GetDistance(m_pMyEnt->enemy->o);

    // Choose a weapon
    for(int i=0;i<MAX_WEAPONS;i++)
    {
        sWeaponScore = 0; // Minimal score for a weapon
        sWeaponScore = i > 1 ? 5 : 0; // Primary are usually better

        if (!m_pMyEnt->mag[i] && WeaponInfoTable[i].eWeaponType != TYPE_MELEE)
        {
             continue;
        }
        else
        {
             sWeaponScore += 5;
        }

        if((flDist >= WeaponInfoTable[i].flMinDesiredDistance) &&
            (flDist <= WeaponInfoTable[i].flMaxDesiredDistance))
        {
                // In desired range for this weapon
            sWeaponScore += 5; // Increase score much

            if(i == GUN_PISTOL || WeaponInfoTable[i].eWeaponType == TYPE_MELEE)
            {
                if(WeaponInfoTable[m_pMyEnt->primary].eWeaponType == TYPE_SNIPER)
                {
                    sWeaponScore += 10; // At a close range, knife & pistol are strong with a sniper like primary weapon
                }
                if(WeaponInfoTable[i].eWeaponType == TYPE_MELEE && WeaponInfoTable[m_pMyEnt->primary].eWeaponType == TYPE_SHOTGUN)
                {
                    sWeaponScore -= 2; // Penalize a bit knife on close range with shotgun
                }
            }
        }
        else if ((flDist < WeaponInfoTable[i].flMinFireDistance) ||
                (flDist > WeaponInfoTable[i].flMaxFireDistance))
        {
            continue; // Wrong distance for this weapon
        }

        if(i == GUN_GRENADE)
        {
            sWeaponScore += 10; // Nades have high priority
        }

        // The ideal distance would be between the Min and Max desired distance.
        // Score on the difference of the avarage of the Min and Max desired distance.
        float flAvarage = (WeaponInfoTable[i].flMinDesiredDistance +
                        WeaponInfoTable[i].flMaxDesiredDistance) / 2.0f;
        float flIdealDiff = fabs(flDist - flAvarage);

        if (flIdealDiff < 0.5f) // Close to ideal distance
            sWeaponScore += 4;
        else if (flIdealDiff <= 1.0f)
            sWeaponScore += 2;

        // Now rate the weapon on available ammo...
        if (WeaponInfoTable[i].sMinDesiredAmmo > 0)
        {
            // Calculate how much percent of the min desired ammo the bot has
            float flDesiredPercent = (float(m_pMyEnt->ammo[i]) /
                                 float(WeaponInfoTable[i].sMinDesiredAmmo)) *
                                 100.0f;

            if (flDesiredPercent >= 400.0f)
                sWeaponScore += 4;
            else if (flDesiredPercent >= 200.0f)
                sWeaponScore += 3;
            else if (flDesiredPercent >= 100.0f)
                sWeaponScore += 1;
        }
        else
        {
            // Not needing ammo is an advantage...
            sWeaponScore += 10;
        }

        if(sWeaponScore > bestWeaponScore)
        {
            bestWeaponScore = sWeaponScore;
            bestWeapon = i;
        }
    }

    if(lastmillis > m_iChangeWeaponDelay)
    {
        SelectGun(bestWeapon);
    }
    return true;
};

void CACBot::Reload(int Gun)
{

};

entity *CACBot::SearchForEnts(bool bUseWPs, float flRange, float flMaxHeight, bool bCarrierSuppliesOnly)
{
    /* Entities are scored on the following things:
        - Visibility
        - For ammo: Need(ie has this bot much of this type or not)
        - distance
    */

    float flDist;
    entity *pNewTargetEnt = NULL;
    waypoint_s *pWptNearBot = NULL, *pBestWpt = NULL;
    short sScore, sHighestScore = 0;

    if ((WaypointClass.m_iWaypointCount >= 1) && bUseWPs)
        pWptNearBot = GetNearestWaypoint(15.0f);

#ifdef WP_FLOOD
    if (!pWptNearBot && bUseWPs)
        pWptNearBot = GetNearestFloodWP(5.0f);
#endif

    loopv(ents)
    {
        sScore = 0;
        entity &e = ents[i];
        vec o(e.x, e.y, S(e.x, e.y)->floor+player1->eyeheight);

        if (!ents[i].spawned) continue;
        if (OUTBORD(e.x, e.y)) continue;
        if (bCarrierSuppliesOnly && e.type != I_HEALTH && e.type != I_HELMET && e.type != I_ARMOUR) continue;
        if (!m_pMyEnt->canpickup(e.type)) continue;

        bool bInteresting = false;
        short sAmmo = 0, sMaxAmmo = 0;

        switch(e.type)
        {
            case I_CLIPS:
                sMaxAmmo = ammostats[GUN_PISTOL].max;
                bInteresting = (m_pMyEnt->ammo[GUN_PISTOL]<sMaxAmmo);
                sAmmo = m_pMyEnt->ammo[GUN_PISTOL];
                break;
            case I_AMMO:
                sMaxAmmo = ammostats[m_pMyEnt->primary].max;
                bInteresting = (m_pMyEnt->ammo[m_pMyEnt->primary]<sMaxAmmo);
                sAmmo = m_pMyEnt->ammo[m_pMyEnt->primary];
                break;
            case I_GRENADE:
                sMaxAmmo = ammostats[GUN_GRENADE].max;
                bInteresting = (m_pMyEnt->mag[GUN_GRENADE]<sMaxAmmo);
                sAmmo = -1;
                break;
            case I_HEALTH:
                sMaxAmmo = powerupstats[0].max;
                bInteresting = (m_pMyEnt->health < sMaxAmmo);
                sAmmo = m_pMyEnt->health;
                break;
            case I_HELMET:
            case I_ARMOUR:
               sMaxAmmo = powerupstats[I_ARMOUR-I_HEALTH].max;
               bInteresting = (m_pMyEnt->armour < sMaxAmmo);
               sAmmo = m_pMyEnt->armour;
               break;
            case I_AKIMBO:
               bInteresting = !m_pMyEnt->akimbo;
               sAmmo = -1;
               break;
        };

        if (!bInteresting)
            continue; // Not an interesting item, skip

        // Score on ammo and need
        // Akimbo & nade
        if (sAmmo == -1)
        {
            sScore += 75; // Bonus
        }
        else
        {
            // Calculate current percentage of max ammo
            float percent = ((float)sAmmo / (float)sMaxAmmo) * 100.0f;
            if (percent > 100.0f) percent = 100.0f;
            sScore += ((100 - short(percent))/2);
        }

        flDist = GetDistance(o);

        if (flDist > flRange) continue;

        // Score on distance
        float f = flDist;
        if (f > 100.0f) f = 100.0f;
        sScore += ((100 - short(f)) / 2);

        waypoint_s *pWptNearEnt = NULL;
        // If this entity isn't visible check if there is a nearby waypoint
        if (!IsReachable(o, flMaxHeight))//(!IsVisible(o))
        {
            if (!pWptNearBot) continue;

#ifdef WP_FLOOD
            if (pWptNearBot->pNode->iFlags & W_FL_FLOOD)
                pWptNearEnt = GetNearestFloodWP(o, 8.0f);
            else
#endif
                pWptNearEnt = GetNearestWaypoint(o, 15.0f);

            if (!pWptNearEnt) continue;
        }

        // Score on visibility
        if (pWptNearEnt == NULL) // Ent is visible
            sScore += 30;
        else
            sScore += 15;

        if (sScore > sHighestScore)
        {
            // Found a valid wp near the bot and the ent,so...lets store it :)
            if (pWptNearEnt)
                pBestWpt = pWptNearEnt;
            else
                pBestWpt = NULL; // Best ent so far doesn't need any waypoints

            sHighestScore = sScore;
            pNewTargetEnt = &ents[i];
        }
    }

    if (pNewTargetEnt)
    {
        ResetWaypointVars();

        // Need waypoints to reach it?
        if (pBestWpt)
        {
            SetCurrentWaypoint(pWptNearBot);
            SetCurrentGoalWaypoint(pBestWpt);
        }

        m_vGoal.x = pNewTargetEnt->x;
        m_vGoal.y = pNewTargetEnt->y;
        m_vGoal.z = S(pNewTargetEnt->x, pNewTargetEnt->y)->floor+player1->eyeheight;
    }

    return pNewTargetEnt;
}

bool CACBot::HeadToTargetEnt()
{
    if (m_pTargetEnt)
    {
        vec o(m_pTargetEnt->x, m_pTargetEnt->y,
                S(m_pTargetEnt->x, m_pTargetEnt->y)->floor+m_pMyEnt->eyeheight);

        if (m_pTargetEnt->spawned && (!UnderWater(m_pMyEnt->o) ||
            !UnderWater(o)))
        {
            bool bIsVisible = false;
            if (m_pCurrentGoalWaypoint)
            {
                if ((GetDistance(o) <= 20.0f) && IsReachable(o, 1.0f))
                    bIsVisible = true;
                else if (HeadToGoal())
                {
                    //debugbeam(m_pMyEnt->o, m_pCurrentWaypoint->pNode->v_origin);
                    //debugbeam(m_pMyEnt->o,
                    //          m_pCurrentGoalWaypoint->pNode->v_origin);
                    AddDebugText("Using WPs for ents");
                    return true;
                }
            }
            else
                bIsVisible = IsVisible(o);

            if (bIsVisible)
            {
                if (m_pCurrentWaypoint || m_pCurrentGoalWaypoint)
                {
                    condebug("ent is now visible");
                    ResetWaypointVars();
                }

                float flHeightDiff = o.z - m_pMyEnt->o.z;
                bool bToHigh = false;
                float flHorizontalDist = Get2DDistance(o);
                if (flHeightDiff > BOT_STEP_HEIGHT && flHeightDiff <= BOT_MAX_JUMP_UP && flHorizontalDist <= 8.0f)
                {
                        if (m_pMyEnt->onfloor)
                            m_pMyEnt->jumpnext = true;
#ifndef RELEASE_BUILD
                            char sz[64];
                            sprintf(sz, "Ent z diff: %f", flHeightDiff);
                            condebug(sz);
#endif
                }
                else if (flHeightDiff > BOT_MAX_JUMP_UP)
                    bToHigh = true;

                if (!bToHigh)
                {
                    AimToVec(o);
                    return true;
                }
            }
        }
    }

    return false;
}

bool CACBot::DoSPStuff()
{
    return HandleCTFObjectives();
}

// Code of CACBot - End
