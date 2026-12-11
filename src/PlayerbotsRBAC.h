/* This file is part of Project SkyFire. See LICENSE.md for copyright information. */
#pragma once
#include "AccountMgr.h"
#include "Config.h"

namespace PlayerbotsRBAC
{
    enum Permission : uint32
    {
        ROOT = 10300,
        STATUS = 10301,
        GODPARTY = 10302,
        GOD = 10303,
        ADD = 10304,
        REMOVE = 10305,
        SUMMON = 10306,
        LIST = 10307,
        RELOAD = 10308,
        CREATE = 10309,
        WIPE = 10310,
        INIT = 10311,
        SELF = 10312,
    };

    inline void Register()
    {
        sAccountMgr->RegisterModulePermissions("mod-playerbots", {
            {ROOT, "Command: playerbots (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.Root", 1)},
            {STATUS, "Command: playerbots status (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.Status", 1)},
            {GODPARTY, "Command: playerbots godparty (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.Godparty", 3)},
            {GOD, "Command: playerbots god (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.God", 3)},
            {ADD, "Command: playerbots add (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.Add", 1)},
            {REMOVE, "Command: playerbots remove (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.Remove", 1)},
            {SUMMON, "Command: playerbots summon (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.Summon", 1)},
            {LIST, "Command: playerbots list (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.List", 1)},
            {RELOAD, "Command: playerbots reload (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.Reload", 1)},
            {CREATE, "Command: playerbots create (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.Create", 1)},
            {WIPE, "Command: playerbots wipe (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.Wipe", 1)},
            {INIT, "Command: playerbots init (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.Init", 1)},
            {SELF, "Command: playerbots self (mod-playerbots)", AccountMgr::GetModulePermissionSecurity("Playerbots.RBAC.Self", 1)},
        });
    }
}
