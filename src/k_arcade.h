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
/// The session (spec, 2): the title and its demos, with the machine's level
/// and INSERT COIN or PRESS START. A press of Start opens the join screen:
/// 45 s for the players at this machine (and, once the LAN call is written,
/// the cabinets on the LAN) to press theirs; the first player's Start again
/// ends it. Then the game's character select, every player seated as Guest
/// (a profile from a USB stick or an SD card comes later), a Guest taking
/// its character's name -- 60 s; the vote on the mode, 3 modes alone, 3
/// others together -- 20 s; the cup and course -- 30 s; and the race. When
/// a timer runs out, the choice at hand is made.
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

/** Whether the arcade mode is on. */
boolean K_ArcadeActive(void);

/** Whether the arcade's title is busy (join or service screen): no attract
    demo starts. */
boolean K_ArcadeHoldsTitle(void);

/** The operator's code, typed as a password (lowercase): turns the mode on.
    True when it was the code. */
boolean K_ArcadeTryCode(const char *password);

/** Every event, before the menus and the game -- even when their responders
    are skipped (a wipe), since a coin is money: the coin key. A coin only
    adds to the credits. True when the event was a coin. */
boolean K_ArcadeCoinResponder(event_t *ev);

/** Before the menus and the game see an event: on the arcade's title, every
    key. In coin mode, with a credit, any button there opens the join screen
    (Gibax, 2026-12-10); in free play, Start. True when the event was taken. */
boolean K_ArcadeResponder(event_t *ev);

/** Each tic of the title screen: the join screen's countdown, and a press
    taken during an attract demo, acted on once the title is back. */
void K_ArcadeTitleTicker(void);

/** M_StartControlPanel asks: true when the menus must not open (the main
    menu, the pause). A finished game is sent back to the title. */
boolean K_ArcadeRefusesMenu(void);

/** Each tic of the menus, before their input: the session's timers. */
void K_ArcadeMenuTicker(void);

/** The character select's end, everyone ready: the mode vote. */
void K_ArcadeCharactersDone(void);

/** Over everything but the console: the title's overlays, the session's
    timers. */
void K_ArcadeDrawer(void);

/** The machine's level (0 to 83) and State (0 to 6) for an amount of XP,
    the XP gained inside that level and the XP the next one costs (0 at the
    last level). */
void K_ArcadeLevelForXP(UINT32 xp, UINT8 *level, UINT8 *state, UINT32 *into, UINT32 *cost);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // __K_ARCADE__
