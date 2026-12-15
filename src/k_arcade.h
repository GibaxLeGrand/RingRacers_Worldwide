// DR. ROBOTNIK'S RING RACERS
//-----------------------------------------------------------------------------
// Copyright (C) 2025 by Kart Krew.
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------
/// \file  k_arcade.h
/// \brief Arcade mode (Arcade Edition): the cabinet and its session flow
///
/// Turned on by -arcade on the command line, or by the operator's code typed
/// as a password in the game's menus (Extras > Password). A real arcade
/// mode:
///
/// - The game's own menus never open: no main menu, no pause, no going back
///   from a screen. A finished game goes back to the title.
/// - No first boot and no tutorial; no challenges either: what is unlocked
///   is the machine's, from arcade.dat (its levels and States, later),
///   never the game's own unlocks.
/// - Its own save: arcade.dat. The game's gamedata, profiles and config are
///   neither read for unlocks nor written while the mode is on; leaving the
///   mode quits the game, which starts as itself next time.
///
/// The session (spec, 2, in the order Gibax set on 2026-12-10): the title
/// and its demos, with the machine's level and INSERT COIN, PRESS ANY BUTTON
/// (coin mode, a credit in) or PRESS START (free play). The press pays its
/// credit and opens the game's character select, its player seated as Guest
/// (a profile from a USB stick or an SD card comes later); the other players
/// at this cabinet join there with any button, a credit each, until everyone
/// in is ready -- 60 s. A Guest takes its character's name. So the cabinet
/// knows how many it brings before the LAN wait: the other cabinets on the
/// LAN (once the call is written), within the game's 16 players; Start goes
/// on without waiting -- 30 s. Then the vote on the mode, 3 modes alone, 3
/// others together -- 20 s; the cup and course -- 30 s; and the race. When a
/// timer runs out, the choice at hand is made.
///
/// The coin, start and test keys, the code and the coin rules are read from
/// arcade.ini in the game's home folder, written with its defaults the first
/// time the mode is on. The test key opens the operator's service screen.

#ifndef __K_ARCADE__
#define __K_ARCADE__

#include "doomtype.h"
#include "d_event.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Reads arcade.ini and arcade.dat; turns the mode on if -arcade was given. */
void K_ArcadeInit(void);

/** The game's characters are loaded: the arcade's unlocks applied again, for
  * a start with -arcade, which applied them before (k_arcade.c). */
void K_ArcadeSkinsLoaded(void);

/** Whether the arcade mode is on. */
boolean K_ArcadeActive(void);

/** Whether the arcade's title is busy (the service screen): no attract demo
    starts. */
boolean K_ArcadeHoldsTitle(void);

/** Whether one of the arcade's reveals covers the screen: the title and its
    demos draw their logo under none (Gibax, 2026-12-14: "cache le logo sous
    l'écran"). */
boolean K_ArcadeRevealShown(void);

/** How far the arcade lifts the stock title's logo, in pixels (0 with the
    mode off): room under it for PRESS START and the credits. */
INT32 K_ArcadeTitleLogoLift(void);

/** Whether the players choose their character's voice (dub) on the
    character select: always outside the arcade mode; in it, as its
    voice_choice says. Without it, every pilot speaks with the default voice
    (voicelanguage). */
boolean K_ArcadeVoiceChoice(void);

/** The operator's code, typed as a password (lowercase): turns the mode on.
    True when it was the code. */
boolean K_ArcadeTryCode(const char *password);

/** Every event, before the menus and the game -- even when their responders
    are skipped (a wipe), since a coin is money: the coin key. A coin only
    adds to the credits. True when the event was a coin. */
boolean K_ArcadeCoinResponder(event_t *ev);

/** Before the menus and the game see an event: on the arcade's title, every
    key -- in coin mode, any button with a credit starts a session (Gibax,
    2026-12-10); in free play, Start. On the LAN wait, Start goes on. True
    when the event was taken. */
boolean K_ArcadeResponder(event_t *ev);

/** Each tic of the title screen: a press taken there or during an attract
    demo, acted on once the title is back. */
void K_ArcadeTitleTicker(void);

/** The character select asks before a player joins: false in coin mode
    without a credit (no PRESS START drawn for the next player then). */
boolean K_ArcadeCanJoin(void);

/** A player joins the character select: their credit is paid, or refused
    with a sound. True when they may join. */
boolean K_ArcadePayJoin(void);

/** M_StartControlPanel asks: true when the menus must not open (the main
    menu, the pause). A finished game is sent back to the title. */
boolean K_ArcadeRefusesMenu(void);

/** Each tic of the menus, before their input: the session's timers. */
void K_ArcadeMenuTicker(void);

/** The character select's end, everyone ready: the LAN wait, then the vote
    on the mode. */
void K_ArcadeCharactersDone(void);

/** The character select's first step, in the arcade mode, in place of the
    profiles: each player's gamepad layout. Seat: a player who sits down
    starts on the first layout; Move: d > 0 (down or right) is the next
    one, d < 0 (up or left) the one before; Draw: their card's layout, the gamepad
    and its controls (x, y: the card's). */
void K_ArcadeLayoutSeat(UINT8 num);
void K_ArcadeLayoutMove(UINT8 num, INT32 d);
void K_ArcadeDrawLayout(UINT8 num, INT32 x, INT32 y);

/** Over everything but the console: the title's overlays, the session's
    timers. */
void K_ArcadeDrawer(void);

/** The machine's level (0 to 83) and State (0 to 6) for an amount of XP,
    the XP gained inside that level and the XP the next one costs (0 at the
    last level). */
void K_ArcadeLevelForXP(UINT32 xp, UINT8 *level, UINT8 *state, UINT32 *into, UINT32 *cost);

/** Y_StartIntermission: a round of the session is over. Each of the
    cabinet's players who finished earns the machine its XP (spec, 5.2), a
    follower is drawn (one the machine has multiplies the race's XP), and
    each level reached draws its prizes. Nothing in a demo. */
void K_ArcadeRoundEnd(void);

/** K_FinishCeremony: a Grand Prix of the session is over, its podium's
    place and its emerald earn their XP; emerald is the Chaos or Super
    Emerald its Sealed Star won (1 to 14), 0 for none. */
void K_ArcadeGrandPrixEnd(UINT8 emerald);

/** K_KartPlayerAfterThink: the arcade's race timer (spec, 3), 99 for each
    person racing, one of its seconds every 1.2 real seconds, 99 again at
    each lap, Time Over at 0. Races of the session only, never a demo. */
void K_ArcadeRaceTimerThink(player_t *player);

/** The race timer's seconds for the HUD, or -1 when it has none. */
INT32 K_ArcadeRaceTimerSeconds(const player_t *player);

/** G_AfterIntermission, after a Match Race or Battle round of the session:
    the cabinet's players are asked to continue (the game's map vote) or
    quit. True when the game waits for their answer; the answer calls
    G_AfterIntermission again. A cabinet that joined a LAN game does not
    hold it: its host's server decides what comes next. */
boolean K_ArcadeAsksContinue(void);

// A Grand Prix's level (Gibax, 2026-12-13): its speed and Master bots, once
// M_StartCup has set it up; the bots' starting level, from the level and not
// the speed (K_BotStartingDifficulty).
void K_ArcadeGrandPrixStart(void);

// A Time Attack run beat a best time that was there (G_UpdateRecordReplays):
// the arcade's bonus XP for a ghost beaten.
void K_ArcadeTimeRecordBeaten(void);

// A Time Attack run finished on map (0-based), in time (UINT32_MAX: no
// contest), as the game updates its records (G_UpdateRecords): the arcade's
// XP for the medal times it beat.
void K_ArcadeTimeAttackRun(INT16 map, tic_t time);

// The laps of a race on map (0-based) in an arcade session, from the map's
// own (K_RaceLapCount, the map default): Death Egg Zone in one.
UINT8 K_ArcadeLapCount(INT16 mapNum, UINT8 laps);
SINT8 K_ArcadeGrandPrixBots(SINT8 speed);

// After a Match Race's map vote, before its race loads (G_AfterIntermission):
// the host sets the race's bots from the cabinet's settings.
void K_ArcadeRoundBots(void);

/** G_AfterIntermission, after a Time Attack run of the session: another
    run, while the map's five minutes last. True when one starts. */
boolean K_ArcadeAttackAgain(void);

/** The game's Quick Retry in a Time Attack, in the arcade mode: any time in
    the map's five minutes, a finished run too, never after them. */
boolean K_ArcadeAllowsRetry(void);

/** The Time Attack's time left on the map, in seconds, for the HUD; -1
    when there is none. */
INT32 K_ArcadeAttackSecondsLeft(void);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // __K_ARCADE__
