# mod-playerbots (SkyFire)

A port of the AzerothCore playerbots system to SkyFire (World of Warcraft
5.4.8 / Mists of Pandaria), intended to populate a test server with bot players
so features such as LFG, LFR, random battlegrounds, arenas and open-world
activity can be exercised without a large human population.

**Command reference:** see [COMMANDS.md](COMMANDS.md) for every GM slash
command and whisper/party order (including what is *not* ported yet, such as
`co` / `nc`).

Upstream references:

* Core fork:  https://github.com/mod-playerbots/azerothcore-wotlk/tree/Playerbot
* Module:     https://github.com/mod-playerbots/mod-playerbots
* AC command wiki: https://github.com/mod-playerbots/mod-playerbots/wiki/Playerbot-Commands

## Status

This module is being ported in phases. What is present today:

* Integrated into SkyFire's new module system (builds + links automatically).
* Configuration (`playerbots.conf.dist`) and a `PlayerbotMgr` that reads it.
* Phase 1 core hooks: socketless bot `WorldSession`, synchronous character
  login, and a per-player tick hook (`PlayerScript::OnUpdate`).
* GM commands and chat orders — full tables in [COMMANDS.md](COMMANDS.md).
* Basic bot AI: follow/assist when grouped, combat fillers, LFG role/proposal
  answers, solo wander, auto-accept trade/duel, corpse loot, and opportunistic
  free repair near repair NPCs.
* Self-bot mode (`.playerbots self`): you move, AI casts fillers / Wave-1
  per-spec rotations (Ret, WW, BM, Shadow, Affliction, Elemental).
* Per-spec rotation framework under `src/rotations/` (Hekili `.simc` as offline
  reference).

### Guilds and charters

Offer a guild charter to an online bot through the normal client interface, or
invite it with `/ginvite BotName`. Socketless bots sign eligible charters and
accept eligible invitations automatically. Turning in a charter adds its bot
signers through the core's normal guild creation process. Membership is saved
in the character database and survives bot logout and server restarts.

`Playerbots.Guild.SignCharters` and `Playerbots.Guild.AcceptInvites` default to
`1`; set either to `0` in `playerbots.conf` and use `.playerbots reload` to
disable that response. Dedicated accounts matching `RandomBots.AccountPrefix`
can be recruited by any eligible player. Human-owned alt bots respond only to
their account owner or a GM. Self-bot players retain manual control.

Normal core rules still apply, including faction restrictions, existing guild
membership, pending invitations, and **one charter signature per account**.
Use bots from different accounts for multiple signatures. Bots do not leave an
existing guild automatically. No database migration is needed.

Requires a core with `WorldSession::SetPacketObserver` (SkyFire commit
`d4b0e568ba` or later). Social responses run on the world thread, including for
throttled bots; pending requests expire after 30 seconds and are discarded on
relogin. The queue is bounded at 1,024 requests, processed at most 16 per tick;
offers dropped during saturation can be sent again.

Validation: `tests/BotGuildPacketsTests.cpp` uses core ByteBuffer headers to
check charter decoding, duplicate-signature notifications, truncated packets,
GUID encoding, and signature requests. For an in-game check, offer a charter
to bots from different accounts, turn it in, then log a member bot out and in
and check the guild roster. Also test `/ginvite` and verify same-account and
opposite-faction charter offers still obey the core rules.

### Self-bot mode

`.playerbots self` attaches AI to **your** character without replacing the
client session:

* You move and jump as normal until you whisper yourself `nc +walk`.
* In combat the AI picks a target (selection / attackers / `attack` order) and
  casts the class filler when you are in range with LoS.
* `nc +walk` / `co +walk` (and `-walk`) lets the bot path to loot, to the right
  target, and out of bad ground, then gives you the keys back while it is idle.
  See [COMMANDS.md](COMMANDS.md).
* `.playerbots init` refreshes gear and spec. On yourself: `.playerbots init`
  or `.playerbots init self`. Whisper a bot `autogear` to upgrade its gear for
  its current spec, or `maintenance` to refresh spells/talents/glyphs/mounts,
  enchant and gem its gear and repair (see [COMMANDS.md](COMMANDS.md)).

Toggle again or `.playerbots self off` to detach.

### Bot auto-creation

The auto-creator provisions dedicated bot accounts and fills them with
characters, so you do not have to create bot accounts/characters by hand. It is
driven entirely by the `Playerbots.AutoCreate.*` keys and is **incremental and
idempotent** - existing accounts and characters are reused, only the missing
ones are created.

* Accounts are named `<AccountPrefix><n>` (e.g. `RNDBOT1` .. `RNDBOTn`) up to
  `Playerbots.AutoCreate.AccountCount`. New accounts get the realm's expansion
  so every race/class is available.
* Each account is filled to `Playerbots.AutoCreate.CharactersPerAccount`
  characters. For each character the faction is chosen by `AlliancePct`, the role
  by `TankPct` / `HealerPct` (remainder become DPS), and a class capable of that
  role plus a valid race for the faction are selected. Characters are created at
  `Playerbots.AutoCreate.Level`. Death Knights and neutral Pandaren are skipped.
* If the start level is at least 10, the character is given the specialization
  matching its rolled role (e.g. a tank Warrior gets Protection) and learns the
  spells that spec grants for its level, so it can actually fill the role. Use
  `.playerbots init` to re-apply this later (after leveling, respec, etc.).

Run it on demand with `.playerbots create`, or set
`Playerbots.AutoCreate.OnStartup = 1` to run it once when the world boots. Newly
created characters are picked up by the random-bot pool automatically.

### Gear and role changes (`.playerbots init`)

`.playerbots init` re-gears an active bot for its **current level** and spec
(level is unchanged unless you pass `relevel`):

* Existing equipment is preserved until a replacement is successfully equipped; each slot is filled
  with the best uncommon-to-epic item the bot can equip, biased toward the
  spec's primary stat (STR/AGI/INT). Armor slots prefer the heaviest armor type
  the class can wear at that level; weapons/shields/off-hands/ranged are chosen
  per class and role. Re-run it after leveling to pull in level-appropriate
  upgrades (e.g. gear a fresh level-80 bot).
* Optional `relevel` rolls a new level in `AutoCreate.MinLevel`–`MaxLevel`
  (set Min=Max for a fixed level), then gears for that level.
* Optional `tele` / `teleport` scatters the bot to a level- and faction-safe
  open-world anchor **after** gear (and after `relevel` if used), so the
  destination matches the bot’s final level. Levels 1–5 go to homebind /
  race spawn instead of a random hub.
* First-time gear on create / first login also scatters when
  `Playerbots.AutoCreate.TeleportOnInit = 1` (default), except levels 1–5
  which stay at their normal starting area.
* Learns remaining **class trainer** spells for the bot's level, plus SkillLine /
  specialization spells.
* Teaches **riding** by level (20/40/60/70/80) and one random mount per unlocked
  tier (normal ground, swift ground, flying, epic flying) from faction pools.
* Add a role token (`tank`/`healer`/`dps`) to change the bot's spec first, then
  re-gear for the new role - e.g. `.playerbots init Arix tank`.

What is **not** implemented yet (tracked in `PORTING.md`):

* Mounts (learn/use a default ground/flying mount).
* Vendor sell-junk, rest/eat/drink, gossip/quest NPC interaction.
* Deeper per-spec combat rotations.
* Full AC-style `co`/`nc` strategy engine, RTSC, loot-lists, item/vendor chat ops.
* The automated LFG/LFR/RBG queue behaviour.

To try it: set `Playerbots.Enable = 1`, then `.playerbots add <charname>` for a
character that is offline. The bot appears in the world at its saved location.

## Building

Nothing special is required. With the SkyFire module system enabled
(`-DMODULES=1`, the default), this folder is compiled into the `modules`
library and linked into `worldserver` automatically.

## Configuration

Copy `playerbots.conf.dist` to `playerbots.conf` next to `worldserver.conf`
(the build also stages a copy next to the binary) and set `Playerbots.Enable = 1`.

## Database (SQL)

Module SQL lives under `sql/` and is **not** applied by the core updater. Apply
files to the matching database:

| Path | Database |
|------|----------|
| [`sql/characters/playerbots_preferred_mounts.sql`](sql/characters/playerbots_preferred_mounts.sql) | **characters** |

Preferred mounts: the table is also created at runtime with
`CREATE TABLE IF NOT EXISTS` on module load, so a fresh characters DB will not
error. Keep the SQL file for tooling, backups, and manual apply.

## Quest travel spawn index

Quest travel loads creature and game-object spawn coordinates into a shared
in-memory index at startup. AI lookups, including missing entries, require no
SQL or connection-pool locks. Creature and game-object IDs are separate; travel
selects the nearest same-map spawn from all positions instead of the first eight.

After changing spawn coordinates, run `.playerbots reload`. The index rebuilds
on the world thread after map workers finish. Its two bulk reads can briefly
delay that update; avoid repeated reloads during load tests. If either read fails
or its table is empty, the previous snapshot is retained and an error is logged.
On initial failure, long-distance objective travel remains unavailable until a
successful reload; nearby objective handling continues. AI never falls back to SQL.

This is a static travel hint, not a live phase/respawn-state index. No schema or
configuration changes are required.

Standalone regression test:

```sh
g++ -std=c++17 -Wall -Wextra -Werror -pthread tests/BotQuestSpawnsTests.cpp -o /tmp/bot-quest-spawns-test
/tmp/bot-quest-spawns-test
```

## Why this is a port, not a drop-in

The upstream module targets AzerothCore, which is WotLK (3.3.5a). SkyFire is
MoP (5.4.8): the class/spell system, talent trees, LFG internals, packet/opcode
layout, and many core APIs differ substantially. Upstream also requires a
*forked core* with extra hooks, so a straight copy does not compile. `PORTING.md`
describes the staged approach used here.

## License

Licensed under the [GNU General Public License v3.0](LICENSE.md).

## Command permissions

Commands register their own RBAC IDs at runtime; no auth SQL is needed. Defaults are set by the `Playerbots.RBAC.*` options in this module's config. Each command can be granted or denied independently using the normal `.rbac account` commands. Overrides are saved in `mod-playerbots.permissions` under `ModuleRBAC.StatePath` (default: `module_rbac` beside worldserver.conf). Keep this directory writable by worldserver, private, and backed up. Use one state directory per worldserver process. `.reload rbac` reloads these files; changing the state directory requires a restart.

- `10300`: `playerbots` (default security 1).
- `10301`: `playerbots status` (default security 1).
- `10302`: `playerbots godparty` (default security 3).
- `10303`: `playerbots god` (default security 3).
- `10304`: `playerbots add` (default security 1).
- `10305`: `playerbots remove` (default security 1).
- `10306`: `playerbots summon` (default security 1).
- `10307`: `playerbots list` (default security 1).
- `10308`: `playerbots reload` (default security 1).
- `10309`: `playerbots create` (default security 1).
- `10310`: `playerbots wipe` (default security 1).
- `10311`: `playerbots init` (default security 1).
- `10312`: `playerbots self` (default security 1).

IDs ending in 90-93 are module default-role bundles. Revoking an account override returns the command to its configured default. Explicit denies override default roles. Console remains controlled by each command's existing console setting. Never reuse IDs for different commands.


### Configurable social behavior

Set `Playerbots.Social.Enable = 1` in `playerbots.conf` and run
`.playerbots reload`. The feature uses server-side rules and curated dialogue;
it requires no external service. It starts disabled in the distributed config.

For quiet play, set `Playerbots.Social.Chat.Quiet = 1` and reload. Queued
conversation replies are cancelled during reload. `Chat.Enable` and the
`Chat.Say`, `Chat.Party`, `Chat.Guild`, and `Chat.Raid` switches provide further
control. Conversation, reply, global line, zone, and per-bot cooldowns are
configurable. By default, a conversation starts only when a human can hear its
channel. Bots check their location, combat state, channel membership, and
listener availability again before each line.

Bot GUIDs provide stable personalities across restarts. Short three-line
exchanges draw on rest needs, quest activity, observed level gains, guilds,
recruitment, and travel. Familiar-partner preference and recent conversation
history are remembered for the current server session. This is rule-based
behavior, with 24 exchanges and four personality styles.

The following actions have independent switches, all initially disabled:

* `Playerbots.Social.Parties.Enable`: assemble a nearby party with one tank,
  one healer, and three damage dealers. The leader continues questing and
  grinding while companions use the existing group combat/follow behavior.
* `Playerbots.Social.Guilds.Enable`: send an available pool bot to a nearby loaded
  guild registrar, buy a charter with its own money, collect the configured
  number of valid signatures, and return to the registrar for native turn-in.
  Charter offers go through the existing packet observer and native signature
  handler, including faction and one-signature-per-account checks. Finished
  guilds recruit through normal guild invitations. Membership persists
  through the core's normal guild system. Formation intervals, guild caps,
  and member caps are configurable.
* `Playerbots.Social.Raids.Enable`: assemble ten nearby, level-eligible guild
  members with two tanks, two healers, and six damage dealers. This first
  version provides raid assembly and existing group combat. Boss-specific
  tactics, raid travel plans, and automatic dungeon/raid completion are future
  work. Raid leaders grind rather than attempting normal quest progression.

Autonomous recruitment uses dedicated random-pool bots. A candidate must be
available, out of combat, nearby, and in the same faction, map, instance, zone,
and configured level band. Player invitations and LFG queues take precedence.
New groups must have a complete roster. One creation attempt per interval,
a global group cap, and a group lifetime bound population churn. At expiry,
a bot-only social group disbands and its members resume solo behavior.
A group that gains a human or player-owned character is released intact to
normal group control.

`sql/characters/playerbots_social.sql` documents the module's ownership tables.
The module creates them lazily when needed, in the character database. Native
guild and group tables retain membership; module ownership records let the
manager resume or clean up its own work after restart. Existing guilds are
never adopted by matching names. All shared social mutations run on the world
thread after the map-update barrier. Candidate selection uses a rotating window
of at most 256 bots, and one conversation is active server-wide.

`.playerbots status` reports effective switches and social counters using its
existing module-owned permission. `.playerbots reload` uses its existing
reload permission. No authentication database permission rows are required.

Validation: compile and run `tests/BotSocialPolicyTests.cpp` as a standalone
C++17 executable. In game, start with chat only, check quiet mode during an
exchange, then enable parties, guilds, and raids individually. Check complete
role composition, restart persistence, group expiry, player-invitation
priority, and transfer of group control when a human joins.


#### Charter journeys and human recruitment

Guild formation uses native charter purchase, offer, signature, and turn-in
handlers. Founders must have the charter fee and inventory space. The module
requires physical registrar interaction for both purchase and turn-in; it
paths to nearby signers to present the charter. Native petition and inventory
records retain the charter and its signatures. A module-owned journey record
stores the registrar and timeout across restarts. Interrupted journeys retain
their normal charter item; the module does not fabricate signatures or funds.
The existing `Playerbots.Guild.SignCharters` setting controls bot signing.

`Playerbots.Social.Guilds.RecruitHumans = 1` permits owned guild leaders to send
normal guild invitations to nearby, eligible human players. They remain free
to accept or decline, and the native invitation settings and ignore checks
apply. `AskHumanSignatures = 1` separately permits normal charter signature
requests when no bot signer is available. Both start disabled.

`HumanCooldown` (default 1,800 seconds per human account) and `HumanInterval`
(default 60 seconds server-wide) limit all unsolicited human offers together.
These cooldowns last for the current server session. Quiet mode suppresses
human offers as well as ambient conversations. Test invitation decline,
auto-decline, ignore, signing from another account, and quiet-mode reload
before enabling recruitment broadly.


#### Local and LookingForGroup channels

`Playerbots.Social.Chat.General` and `Playerbots.Social.Chat.LFG` independently
control native General and LookingForGroup channel speech. Quiet mode covers
both. Native channel names come from the server's channel and area data.
Channel membership, local-zone/city restrictions, minimum speaking level,
bans, mutes, and recipient ignore settings remain in force. A small core
channel accessor exposes membership and speaking state for module checks.

General conversations use a shared `GeneralCooldown` (180 seconds by default).
LFG uses `LFGCooldown` (300 seconds). These complement the existing global,
zone and per-bot cooldowns. With audience checking enabled, a human must be
joined to the matching channel. The module checks membership without changing
human channel subscriptions.

LFG exchanges name the bots' actual levels and combat roles. Only available,
ungrouped, compatible-level pool bots participate. Players can send a normal
party invitation; bots use their existing invitation and group behavior.
Automatic bot-party formation has its own independent switch. Recruitment
announcements describe availability and do not create or queue a dungeon.
`.playerbots status` includes effective General/LFG switches and line counters.

Charter founders search for eligible signature candidates within `Playerbots.Social.Guilds.SignatureSearchRange` (default 2000 yards) and keep one target while travelling, then return to the registrar for native turn-in. The existing party recruitment range is independent. Status reports the per-faction guild cap and the current charter stage/signature count. Long travel routes use navmesh corners when smoothing exceeds its point budget; arrival includes height so a roof cannot count as an indoor destination.

Signature selection considers nearby pool bots in distance order and checks at most 12 routes per selection. Unreachable candidates are skipped for one minute; an active pursuit is checked again as the founder travels. This avoids following a bot across an impassable cliff merely because its map coordinates are close.

## Database chat catalogue

Ambient conversations, LFG exchanges and battleground callouts are cached from the world database. Edit the tables, then run `.playerbots chat reload`; a rebuild or restart is not required for subsequent wording changes. `.playerbots chat status` shows the source, active spoken-line count and rejected rows. These commands reuse the existing playerbot reload/status RBAC permissions.

The initial catalogue has **500 unique spoken lines**: 153 three-line exchanges (459 lines, including the LFG exchange) and 41 battleground lines. It preserves the original 100 lines and adds 400 lines with profanity and rowdy humor. The three lines of a conversation are stored together to keep replies coherent.

- `playerbots_social_dialogue`: `id`, `topic`, `enabled`, `weight`, `opener`, `response`, `closing`.
- Topics: 0 Greeting, 1 Rest, 2 Quest, 3 Level, 4 Party, 5 Guild, 6 Raid, 7 Journey, 8 LFG.
- `playerbots_social_battleground_line`: `id`, `objective`, `carrying`, `enabled`, `weight`, `text`.
- Battleground objectives use the exact keys already stored in the table. `carrying` is 0 for no flag, 1 for carrying, or 2 for either. Keep tactical text appropriate to its objective.
- Set `enabled=0` to disable an entry. Weights from 1 through 10000 control relative selection frequency within the topic or applicable objective. Disabling every entry in a topic or objective silences that pool.
- Ambient lines support `{name}` once per line. LFG additionally supports `{level}`, `{role}`, `{partner_level}`, `{partner_role}` and `{activity}`, each once per line. Battleground lines have no placeholders. Unknown placeholders, embedded newlines, empty text and templates longer than 200 bytes are rejected. Rendered messages must remain below 255 bytes.
- Existing chat switches, audience checks, mute handling and cooldowns still apply. Reload cancels any pending exchange so disabled wording is not sent afterward. It does not reset chat cooldowns or reload the bot pool.
- Missing tables at startup use compiled legacy phrases. A failed reload retains the current cache. Empty or disabled database pools do not silently reactivate fallback phrases.

Example in the world database:

```sql
UPDATE playerbots_social_dialogue
SET opener='Back for more trouble, {name}?', weight=2
WHERE id=1001;

UPDATE playerbots_social_battleground_line SET enabled=0 WHERE id=1001;
```

Then use:

```text
.playerbots chat reload
.playerbots chat status
```

Use an unused positive ID for new entries. The migration uses `INSERT IGNORE`, so reapplying it preserves administrator edits and custom rows.

### Install the chat tables

The module has no automatic SQL importer. Manually import [sql/world/2026_12_22_world_00.sql](sql/world/2026_12_22_world_00.sql) into your **world database** before starting the updated module. This module-owned file uses the core filename format `YYYY_MM_DD_world_NN.sql`; it is distributed in this repository and does not go through the core updater.

From a MySQL/MariaDB client connected to your server, replace `your_world_database` with the configured world database name and use the module file's full path:

```sql
USE your_world_database;
SOURCE /path/to/mod-playerbots/sql/world/2026_12_22_world_00.sql;
```

On Windows, use a path such as `D:/SkyFire/source/SkyFire_548/modules/mod-playerbots/sql/world/2026_12_22_world_00.sql`. The import creates and seeds only the two chat tables described above. Keep applied files unchanged; future module SQL updates use new dated filenames and are imported manually in filename order within the appropriate database directory.

If the updated server is already running, execute `.playerbots chat reload` after importing, then `.playerbots chat status`. The initial seed reports `source=database, phrases=500, exchanges=153, battleground lines=41, rejected=0`. Later wording edits only require the chat reload command.
