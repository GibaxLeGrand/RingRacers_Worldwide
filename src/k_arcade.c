// DR. ROBOTNIK'S RING RACERS
//-----------------------------------------------------------------------------
// Copyright (C) 2025 by Kart Krew.
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------
/// \file  k_arcade.c
/// \brief Arcade mode (Arcade Edition): the cabinet and its session flow

#include "doomdef.h"
#include "k_arcade.h"
#include "command.h"
#include "console.h"
#include "byteptr.h"
#include "d_clisrv.h" // SV_StopServer, SV_ResetServer
#include "d_main.h" // srb2home, D_StartTitle
#include "d_netcmd.h" // cv_playername, cv_antigrief
#include "doomstat.h"
#include "g_demo.h"
#include "g_game.h"
#include "g_input.h"
#include "g_state.h"
#include "hu_stuff.h" // chat_on
#include "d_net.h" // D_CloseConnection
#include "i_net.h" // I_NetMakeNode
#include "i_system.h"
#include "i_time.h" // I_GetTime
#include "k_bot.h" // MAXBOTDIFFICULTY
#include "k_follower.h"
#include "k_grandprix.h" // grandprixinfo
#include "k_hud.h" // K_DrawMapThumbnail
#include "k_menu.h"
#include "k_profiles.h"
#include "k_dubs.h" // cv_voicelanguage, dublanguage_cons_t
#include "keys.h"
#include "m_argv.h"
#include "m_cond.h"
#include "m_misc.h" // M_SaveConfig
#include "m_random.h"
#include "music.h"
#include "p_local.h" // P_DoTimeOver, cv_tilting
#include "r_draw.h" // R_GetTranslationColormap
#include "r_skins.h"
#include "r_state.h" // sprites
#include "s_sound.h"
#include "sounds.h"
#include "st_stuff.h" // faceprefix
#include "v_video.h"
#include "w_wad.h" // W_CachePatchName
#include "z_zone.h" // PU_CACHE

// cvars.cpp: the seconds a checkpoint gives the race timer, the host's.
extern consvar_t cv_arcadecheckpoint;

#define ARCADE_INI "arcade.ini"
#define ARCADE_DAT "arcade.dat"

#define ARCADE_MAXKEYS 8
#define ARCADE_MAXCODE 32
#define ARCADE_MAXCREDITS 99
#define ARCADE_MAXLEVEL 83 // the spec's last level; K_ArcadeMaxLevel has the machine's
#define ARCADE_OWNEDLEN 4096
#define ARCADE_XP_COIN 50 // a coin or credit (spec, 5.2)

// The session's timers (spec, 2).
// The characters, with each player's gamepad layout as their first step:
// the 60 s they had, and the 15 s the layouts had on their own screen.
#define ARCADE_CHARSTIME (75*TICRATE)
#define ARCADE_LANTIME (30*TICRATE)
#define ARCADE_LANSEARCHTIME (3*TICRATE) // the search before this cabinet opens its lobby
#define ARCADE_MODETIME (20*TICRATE)
#define ARCADE_GPLEVELTIME (15*TICRATE) // a Grand Prix's level (Gibax, 2026-12-13)
#define ARCADE_COURSETIME (30*TICRATE)

// After a Match Race or Battle round, continue or quit (Gibax, 2026-12-10).
#define ARCADE_CONTINUETIME (10*TICRATE)

// A Time Attack's time on its map, its runs and retries all in it (Gibax,
// 2026-12-10).
#define ARCADE_ATTACKTIME (5*60*TICRATE)

// The defaults follow the usual arcade encoder layout: 1 and 2 start,
// 5 and 6 coin, 9 service (F2 is the test switch's key in most emulators).
#define ARCADE_DEFAULT_START "1, 2, ENTER, START BUTTON"
#define ARCADE_DEFAULT_COIN "5, 6"
#define ARCADE_DEFAULT_TEST "9, F2"
#define ARCADE_DEFAULT_CODE "arcade"

static const char arcade_default_ini[] =
	"# Ring Racers Worldwide -- arcade mode, the cabinet's settings.\n"
	"# Read when the game starts. Keys are the game's key names: a letter or a\n"
	"# digit, ENTER, F2, START BUTTON, A BUTTON... several separated by commas.\n"
	"\n"
	"# freeplay: every press of Start plays. coin: one credit a player.\n"
	"mode = freeplay\n"
	"coins_per_credit = 1\n"
	"\n"
	"start_keys = " ARCADE_DEFAULT_START "\n"
	"coin_keys = " ARCADE_DEFAULT_COIN "\n"
	"test_keys = " ARCADE_DEFAULT_TEST "\n"
	"\n"
	"# Match Race bots: off, or their level, 1 to 13 (13 is the game's MAX);\n"
	"# how many race in all, 2 to 16: the bots fill the places the people\n"
	"# leave (8: 7 bots with one person, 6 with two...); and whether they\n"
	"# race too when several people do (yes or no).\n"
	"match_bots = off\n"
	"match_players = 8\n"
	"match_bots_together = yes\n"
	"\n"
	"# The voices (dubs): whether each player chooses their character's voice\n"
	"# on the character select (yes), or everyone speaks with the default one\n"
	"# (default); and that default voice: Default (the game's own) or a dub's\n"
	"# name, as the dub list gives it.\n"
	"voice_choice = yes\n"
	"default_voice = Default\n"
	"\n"
	"# The screen tilting with the slopes and turns (the game's Screen Tilting):\n"
	"# yes or no.\n"
	"screen_tilt = no\n"
	"\n"
	"# The gamepad each player's card shows on the character select, where\n"
	"# they choose their controls: saturn (the game's Saturn pad), or modern.\n"
	"controls_pad = saturn\n"
	"\n"
	"# The race timer: the seconds each checkpoint gives, 1 to 99. In a LAN\n"
	"# race, the cabinet that hosts it decides.\n"
	"timer_checkpoint = 30\n"
	"\n"
	"# Typed as a password in the game's menus (Extras > Password) turns the\n"
	"# arcade mode on. Its service screen (a test key) quits the game.\n"
	"code = " ARCADE_DEFAULT_CODE "\n";

// What the machine owns at State 0 (spec, 5.3), by the game's names. It is
// always owned, whatever arcade.dat says: arcade.dat lists what the levels
// won on top. The 2.4 data does not lock these nine characters, but it
// locks every cup, the first three included, and **every one of the 100
// colors** (a spray can each, unlocks.pk3:soc/UNLOCKS_0500_COLORS): with no
// list of colors, the first test had Default alone.
//
// The colors: Default (the character's own, never locked) and the spec's
// ten -- Blue, Red, Yellow, Orange, Green, Black, White, Brown, Purple,
// Pink -- then its "5 base colors", which it does not name: Violet, the
// one of the game's own nine base colors (the spray cans marked True) the
// spec leaves out, and Cyan, Grey, Gold and Lime (chosen here, for Gibax
// to confirm).
#define ARCADE_DEFAULT_SKINS "sonic, tails, knuckles, eggman, amy, fang, motobug, mighty, metalsonic"
#define ARCADE_DEFAULT_COLORS "blue, red, yellow, orange, green, black, white, brown, purple, pink, " \
	"violet, cyan, grey, gold, lime"
#define ARCADE_DEFAULT_CUPS "rr_ring, rr_sneaker, rr_spring"

typedef struct
{
	INT32 key[ARCADE_MAXKEYS];
	UINT8 num;
} arcadekeys_t;

typedef enum
{
	ARCADE_TITLE,   // attract: the title and its demos
	ARCADE_SERVICE, // the operator's screen
	ARCADE_FLOW,    // the session's screens, then its game
} arcadephase_t;

typedef enum
{
	STAGE_NONE,
	STAGE_CHARS,  // the game's character select, where the players join
	STAGE_LAN,    // the wait for the other cabinets on the LAN
	STAGE_MODE,   // the vote on the mode
	STAGE_GPLEVEL, // a Grand Prix's level: its bots, and its XP
	STAGE_COURSE, // the game's cup, course and time attack screens
	STAGE_CONTINUE, // after a round: continue, or quit
} arcadestage_t;

typedef enum
{
	CONTINUE_NONE,
	CONTINUE_ASKING, // the question is on the screen
	CONTINUE_YES,    // answered: G_AfterIntermission goes on to the vote
} arcadecontinue_t;

typedef enum
{
	SERVICE_MODE,
	SERVICE_COINS,
	SERVICE_CLEAR,
	SERVICE_BOTS,
	SERVICE_PLAYERS,
	SERVICE_BOTSTOGETHER,
	SERVICE_VOICECHOICE,
	SERVICE_VOICE,
	SERVICE_TILT,
	SERVICE_NORMAL,
	SERVICE_QUIT,
	SERVICE_RETURN,
	NUMSERVICEITEMS
} arcadeserviceitem_t;

typedef enum
{
	OWN_SKINS,
	OWN_FOLLOWERS,
	OWN_COLORS,
	OWN_CUPS,
	OWN_MAPS,
	NUMOWNED
} arcadeowned_t;

static const char *const arcade_ownednames[NUMOWNED] = {
	"skins", "followers", "colors", "cups", "maps"
};

#define ARCADE_MAXMODES 3
#define ARCADE_ALLCHAOS 0x7F // the 7 Chaos Emeralds' bits

static struct
{
	boolean active;

	// arcade.ini
	boolean freeplay;
	UINT8 coinspercredit;
	UINT8 botlevel;        // Match Race bots: 0 none, else their level (1 to MAXBOTDIFFICULTY)
	UINT8 players;         // how many race in all: the bots fill the places the people leave
	boolean botstogether;  // and with several people too
	boolean voicechoice;   // the players choose their voice (dub), or all have the default
	char voice[32];        // the default voice: "" keeps the game's (voicelanguage)
	boolean screentilt;    // the game's Screen Tilting
	UINT8 timercheckpoint; // the race timer's seconds for a checkpoint
	arcadekeys_t start, coin, test;
	char code[ARCADE_MAXCODE+1];

	// arcade.dat
	UINT32 xp;
	UINT8 credits;
	UINT8 coins;
	UINT8 emeralds; // the Chaos Emeralds its Grand Prix won, a bit each (1 to 7)
	char owned[NUMOWNED][ARCADE_OWNEDLEN]; // lowercase, separated by commas

	arcadephase_t phase;

	// The session's screens.
	arcadestage_t stage;
	tic_t stageleft;
	UINT8 modepos[MAXSPLITSCREENPLAYERS];
	boolean modevoted[MAXSPLITSCREENPLAYERS];

	// The Grand Prix's level (0 to ARCADE_GPLEVELS-1), and the mode vote's
	// item that starts it.
	UINT8 gplevel;
	UINT8 gpwinner;

	// Each player's gamepad layout, chosen on the character select, and the
	// pad its card shows (controls_pad: the game's Saturn pad, or modern).
	UINT8 layoutpos[MAXSPLITSCREENPLAYERS];
	boolean saturnpad;

	// The service screen.
	UINT8 serviceitem;

	// What the last level-up gave, shown on the title.
	char news[192];

	// The LAN (spec, 2): this cabinet hosts the session's netgame, nobody
	// having been found on the LAN; the search's next ask; the node of
	// this machine's own address, asked as well as the broadcast.
	boolean lanhost, lanjoining;
	tic_t lanask;
	INT32 lannode;

	// The LAN lobby (Gibax, 2026-12-13): from the LAN screen on, this
	// cabinet's server open to the others, or the host's it joined; the
	// search left before it opens one; the vote on the mode its players
	// share, each player's choice by player number, the host's ask sent.
	boolean lanlobby;
	tic_t lansearch;
	boolean netvote, netvotesent;
	UINT8 netmode[MAXPLAYERS];
	boolean netvoted[MAXPLAYERS];

	// Continue or quit, after a round; the cursor: 0 continue, 1 quit.
	arcadecontinue_t continuing;
	UINT8 continuepos;

	// The game's map vote, opened from the menus: due on the console's
	// buffer, and for which gametype.
	boolean votepending;
	INT16 votegametype;

	// The Time Attack's time on its map, counted from its first run.
	boolean attacking;
	tic_t attackleft;

	// A press of Start or Test on the title or during an attract demo, acted
	// on by the title's ticker.
	boolean pendingstart;
	boolean pendingtest;
	INT32 pendingdevice;
} arcade;

// The machine's levels: each State's last level and what a level in it costs
// (Arcade Edition spec, 5.3). Level 0 is State 0; 91 500 XP reach level 83
// (arcade_last below: more levels with addons).
static const struct
{
	UINT8 last;
	UINT16 cost;
} arcade_states[] = {
	{13,  400},
	{29,  600},
	{43,  800},
	{53, 1200},
	{66, 1500},
	{83, 2000},
};

#define NUMARCADESTATES (sizeof arcade_states / sizeof *arcade_states)

// The levels the machine uses: the spec's, unless a State has more prizes
// than the spec gives it levels, as with the RingRacersExtend pack's
// characters and cups (Gibax, 2026-12-15: "augmenter le cap des lv en
// fonction des persos a debloquer"): that State then has a level for each
// of its prizes, and the States after it start later. Each State's last
// level, 0 until K_ArcadeComputeLevels counted the prizes.
static UINT8 arcade_last[NUMARCADESTATES];

#define ARCADE_LEVELCAP 250 // a level is a UINT8

static UINT8 K_ArcadeLast(size_t state)
{
	return arcade_last[state] ? arcade_last[state] : arcade_states[state].last;
}

static UINT8 K_ArcadeMaxLevel(void)
{
	return K_ArcadeLast(NUMARCADESTATES - 1);
}

static UINT32 K_ArcadeLevelCost(UINT8 level)
{
	size_t i;

	for (i = 0; i < NUMARCADESTATES; i++)
	{
		if (level <= K_ArcadeLast(i))
			return arcade_states[i].cost;
	}

	return 0;
}

static UINT8 K_ArcadeStateOfLevel(UINT8 level)
{
	size_t i;

	if (level == 0)
		return 0;

	for (i = 0; i < NUMARCADESTATES; i++)
	{
		if (level <= K_ArcadeLast(i))
			return (UINT8)(i + 1);
	}

	return (UINT8)NUMARCADESTATES;
}

void K_ArcadeLevelForXP(UINT32 xp, UINT8 *level, UINT8 *state, UINT32 *into, UINT32 *cost)
{
	const UINT8 maxlevel = K_ArcadeMaxLevel();
	UINT8 lvl = 0;
	UINT32 left = xp;

	while (lvl < maxlevel)
	{
		const UINT32 next = K_ArcadeLevelCost(lvl + 1);

		if (left < next)
			break;

		left -= next;
		lvl++;
	}

	*level = lvl;
	*state = K_ArcadeStateOfLevel(lvl);
	*into = (lvl < maxlevel) ? left : 0;
	*cost = (lvl < maxlevel) ? K_ArcadeLevelCost(lvl + 1) : 0;
}

//
// Text
//

static char *K_ArcadeTrim(char *s)
{
	char *end;

	while (*s == ' ' || *s == '\t')
		s++;

	end = s + strlen(s);
	while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
		end--;
	*end = '\0';

	return s;
}

static void K_ArcadeLower(char *s)
{
	for (; *s; s++)
	{
		if (*s >= 'A' && *s <= 'Z')
			*s = (char)(*s - 'A' + 'a');
	}
}

// Whether a name is in a list of names separated by commas, case ignored.
static boolean K_ArcadeInList(const char *p, const char *name)
{
	char want[64];

	if (p == NULL)
		return false;

	strlcpy(want, name, sizeof want);
	K_ArcadeLower(want);

	while (*p != '\0')
	{
		const char *end = strchr(p, ',');
		size_t len = (end != NULL) ? (size_t)(end - p) : strlen(p);

		while (len > 0 && (*p == ' ' || *p == '\t'))
		{
			p++;
			len--;
		}
		while (len > 0 && (p[len-1] == ' ' || p[len-1] == '\t'))
			len--;

		if (len == strlen(want) && !strncmp(p, want, len))
			return true;

		if (end == NULL)
			break;
		p = end + 1;
	}

	return false;
}

// What State 0 gives, for one of the machine's lists.
static const char *K_ArcadeBaseList(arcadeowned_t list)
{
	switch (list)
	{
		case OWN_SKINS: return ARCADE_DEFAULT_SKINS;
		case OWN_COLORS: return ARCADE_DEFAULT_COLORS;
		case OWN_CUPS: return ARCADE_DEFAULT_CUPS;
		default: return NULL;
	}
}

// Whether the machine owns a name: State 0's, or won since (arcade.dat).
static boolean K_ArcadeOwns(arcadeowned_t list, const char *name)
{
	return (K_ArcadeInList(K_ArcadeBaseList(list), name)
		|| K_ArcadeInList(arcade.owned[list], name));
}

//
// Files
//

static void K_ArcadePath(char *out, size_t size, const char *name)
{
	snprintf(out, size, "%s%s%s", srb2home, PATHSEP, name);
}

// A list of key names, separated by commas. The names unknown to the game
// are said and left out; an empty result keeps the keys there were.
static void K_ArcadeParseKeys(const char *what, const char *value, arcadekeys_t *keys)
{
	arcadekeys_t parsed = {{0}, 0};
	char buf[256];
	char *tok, *next;

	strlcpy(buf, value, sizeof buf);

	for (tok = buf; tok != NULL; tok = next)
	{
		char *name;
		INT32 keynum;

		next = strchr(tok, ',');
		if (next != NULL)
			*next++ = '\0';

		name = K_ArcadeTrim(tok);
		if (name[0] == '\0')
			continue;

		// One character is the key itself, which the game numbers in lowercase.
		if (name[1] == '\0')
			K_ArcadeLower(name);

		keynum = G_KeyStringtoNum(name);
		if (keynum <= 0)
		{
			CONS_Alert(CONS_WARNING, "arcade.ini: %s: no key is named \"%s\"\n", what, name);
			continue;
		}

		if (parsed.num < ARCADE_MAXKEYS)
			parsed.key[parsed.num++] = keynum;
	}

	if (parsed.num == 0)
	{
		CONS_Alert(CONS_WARNING, "arcade.ini: %s: no key, the ones before kept\n", what);
		return;
	}

	*keys = parsed;
}

static boolean K_ArcadeHasKey(const arcadekeys_t *keys, INT32 keynum)
{
	UINT8 i;

	for (i = 0; i < keys->num; i++)
	{
		if (keys->key[i] == keynum)
			return true;
	}

	return false;
}

// Calls apply(key, value) for each "key = value" line of a file; '#' and ';'
// start a comment. The key comes lowercase. False when there is no file.
static boolean K_ArcadeReadPairs(const char *name, void (*apply)(const char *, char *))
{
	char path[512];
	char line[ARCADE_OWNEDLEN + 64];
	FILE *f;

	K_ArcadePath(path, sizeof path, name);
	f = fopen(path, "r");
	if (f == NULL)
		return false;

	while (fgets(line, sizeof line, f) != NULL)
	{
		char *comment, *eq, *k, *value;

		if ((comment = strpbrk(line, "#;")) != NULL)
			*comment = '\0';

		if ((eq = strchr(line, '=')) == NULL)
			continue;
		*eq = '\0';

		k = K_ArcadeTrim(line);
		value = K_ArcadeTrim(eq + 1);
		K_ArcadeLower(k);

		if (k[0] != '\0')
			apply(k, value);
	}

	fclose(f);
	return true;
}

static void K_ArcadeApplyIni(const char *k, char *value)
{
	if (!strcmp(k, "mode"))
	{
		K_ArcadeLower(value);
		if (!strcmp(value, "freeplay"))
			arcade.freeplay = true;
		else if (!strcmp(value, "coin"))
			arcade.freeplay = false;
		else
			CONS_Alert(CONS_WARNING, "arcade.ini: mode is freeplay or coin, not \"%s\"\n", value);
	}
	else if (!strcmp(k, "timer_checkpoint"))
	{
		const INT32 n = atoi(value);
		if (n >= 1 && n <= 99)
			arcade.timercheckpoint = (UINT8)n;
		else
			CONS_Alert(CONS_WARNING, "arcade.ini: timer_checkpoint is 1 to 99 seconds, not \"%s\"\n", value);
	}
	else if (!strcmp(k, "coins_per_credit"))
	{
		const INT32 n = atoi(value);
		if (n >= 1 && n <= 9)
			arcade.coinspercredit = (UINT8)n;
		else
			CONS_Alert(CONS_WARNING, "arcade.ini: coins_per_credit is 1 to 9, not \"%s\"\n", value);
	}
	else if (!strcmp(k, "match_bots"))
	{
		const INT32 n = atoi(value);
		K_ArcadeLower(value);
		if (!strcmp(value, "off"))
			arcade.botlevel = 0;
		else if (n >= 1 && n <= MAXBOTDIFFICULTY)
			arcade.botlevel = (UINT8)n;
		else
			CONS_Alert(CONS_WARNING, "arcade.ini: match_bots is off or 1 to %d, not \"%s\"\n", MAXBOTDIFFICULTY, value);
	}
	else if (!strcmp(k, "match_players"))
	{
		const INT32 n = atoi(value);
		if (n >= 2 && n <= MAXPLAYERS)
			arcade.players = (UINT8)n;
		else
			CONS_Alert(CONS_WARNING, "arcade.ini: match_players is 2 to %d, not \"%s\"\n", MAXPLAYERS, value);
	}
	else if (!strcmp(k, "match_bot_count"))
	{
		// The ini before match_players (2026-12-13): the bots with one
		// person, so that person and them. A match_players the service
		// screen writes comes after it in the file, and is read last.
		const INT32 n = atoi(value);
		if (n >= 1 && n <= MAXPLAYERS - 1)
			arcade.players = (UINT8)(n + 1);
		else
			CONS_Alert(CONS_WARNING, "arcade.ini: match_bot_count is 1 to %d, not \"%s\"\n", MAXPLAYERS - 1, value);
	}
	else if (!strcmp(k, "match_bots_together"))
	{
		K_ArcadeLower(value);
		if (!strcmp(value, "yes"))
			arcade.botstogether = true;
		else if (!strcmp(value, "no"))
			arcade.botstogether = false;
		else
			CONS_Alert(CONS_WARNING, "arcade.ini: match_bots_together is yes or no, not \"%s\"\n", value);
	}
	else if (!strcmp(k, "voice_choice"))
	{
		K_ArcadeLower(value);
		if (!strcmp(value, "yes"))
			arcade.voicechoice = true;
		else if (!strcmp(value, "default"))
			arcade.voicechoice = false;
		else
			CONS_Alert(CONS_WARNING, "arcade.ini: voice_choice is yes or default, not \"%s\"\n", value);
	}
	else if (!strcmp(k, "controls_pad"))
	{
		K_ArcadeLower(value);
		if (!strcmp(value, "modern"))
			arcade.saturnpad = false;
		else if (!strcmp(value, "saturn"))
			arcade.saturnpad = true;
		else
			CONS_Alert(CONS_WARNING, "arcade.ini: controls_pad is modern or saturn, not \"%s\"\n", value);
	}
	else if (!strcmp(k, "screen_tilt"))
	{
		K_ArcadeLower(value);
		if (!strcmp(value, "yes"))
			arcade.screentilt = true;
		else if (!strcmp(value, "no"))
			arcade.screentilt = false;
		else
			CONS_Alert(CONS_WARNING, "arcade.ini: screen_tilt is yes or no, not \"%s\"\n", value);
	}
	else if (!strcmp(k, "default_voice"))
		strlcpy(arcade.voice, value, sizeof arcade.voice);
	else if (!strcmp(k, "start_keys"))
		K_ArcadeParseKeys(k, value, &arcade.start);
	else if (!strcmp(k, "coin_keys"))
		K_ArcadeParseKeys(k, value, &arcade.coin);
	else if (!strcmp(k, "test_keys"))
		K_ArcadeParseKeys(k, value, &arcade.test);
	else if (!strcmp(k, "code"))
	{
		// M_TryPassword compares the password lowercase.
		strlcpy(arcade.code, value, sizeof arcade.code);
		K_ArcadeLower(arcade.code);
	}
	else
		CONS_Alert(CONS_WARNING, "arcade.ini: unknown setting \"%s\"\n", k);
}

static void K_ArcadeApplyDat(const char *k, char *value)
{
	const unsigned long n = strtoul(value, NULL, 10);
	UINT8 i;

	if (!strcmp(k, "xp"))
		arcade.xp = (UINT32)n;
	else if (!strcmp(k, "credits"))
		arcade.credits = (UINT8)((n > ARCADE_MAXCREDITS) ? ARCADE_MAXCREDITS : n);
	else if (!strcmp(k, "coins"))
		arcade.coins = (UINT8)((n > 9) ? 9 : n);
	else if (!strcmp(k, "emeralds"))
		arcade.emeralds = (UINT8)(n & ARCADE_ALLCHAOS);
	else for (i = 0; i < NUMOWNED; i++)
	{
		if (!strcmp(k, arcade_ownednames[i]))
		{
			strlcpy(arcade.owned[i], value, sizeof arcade.owned[i]);
			K_ArcadeLower(arcade.owned[i]);
			break;
		}
	}
}

static void K_ArcadeWriteDefaultIni(void)
{
	char path[512];
	FILE *f;

	K_ArcadePath(path, sizeof path, ARCADE_INI);

	if ((f = fopen(path, "r")) != NULL)
	{
		fclose(f);
		return;
	}

	if ((f = fopen(path, "w")) == NULL)
	{
		CONS_Alert(CONS_WARNING, "arcade: could not write %s\n", path);
		return;
	}

	fputs(arcade_default_ini, f);
	fclose(f);
	CONS_Printf("arcade: wrote %s with its defaults\n", path);
}

// Sets one "name = value" line of arcade.ini, the rest of the file (comments
// included) as it was; the line is added at the end if the file has none.
static void K_ArcadeSetIniValue(const char *name, const char *value)
{
	char path[512];
	char out[8192];
	char line[512];
	char setting[256];
	size_t len = 0;
	boolean found = false;
	FILE *f;

	// The line is built once, here, into a buffer of its own: va() has a
	// single buffer, and a value made by va() that goes through va() again
	// is read while it is overwritten (the first test's arcade.ini had
	// "coins_per_credit = coins_per_credit = ..." and a screen of blank
	// lines).
	snprintf(setting, sizeof setting, "%s = %s\n", name, value);

	K_ArcadeWriteDefaultIni();
	K_ArcadePath(path, sizeof path, ARCADE_INI);

	out[0] = '\0';

	if ((f = fopen(path, "r")) != NULL)
	{
		while (fgets(line, sizeof line, f) != NULL)
		{
			char k[64];
			const char *eq = strchr(line, '=');
			const char *hash = strpbrk(line, "#;");
			const char *text = line;

			// The line's setting, if it has one before any comment.
			k[0] = '\0';
			if (eq != NULL && (hash == NULL || hash > eq))
			{
				size_t n = (size_t)(eq - line);
				if (n >= sizeof k)
					n = sizeof k - 1;
				memcpy(k, line, n);
				k[n] = '\0';
				{
					const char *t = K_ArcadeTrim(k);
					memmove(k, t, strlen(t) + 1);
				}
				K_ArcadeLower(k);
			}

			if (!found && !strcmp(k, name))
			{
				text = setting;
				found = true;
			}

			if (len + strlen(text) + 1 >= sizeof out)
				break; // an arcade.ini this long is not the game's
			strlcpy(out + len, text, sizeof out - len);
			len += strlen(text);
		}
		fclose(f);
	}

	if (!found)
	{
		if (len + strlen(setting) + 1 < sizeof out)
		{
			strlcpy(out + len, setting, sizeof out - len);
			len += strlen(setting);
		}
	}

	if ((f = fopen(path, "w")) == NULL)
	{
		CONS_Alert(CONS_WARNING, "arcade: could not write %s\n", path);
		return;
	}

	fputs(out, f);
	fclose(f);
}

static void K_ArcadeSaveDat(void)
{
	char path[512];
	FILE *f;
	UINT8 i;

	K_ArcadePath(path, sizeof path, ARCADE_DAT);

	if ((f = fopen(path, "w")) == NULL)
	{
		CONS_Alert(CONS_WARNING, "arcade: could not write %s\n", path);
		return;
	}

	fprintf(f,
		"# Ring Racers Worldwide -- the arcade machine's save, written by the game.\n"
		"xp = %u\n"
		"credits = %u\n"
		"coins = %u\n"
		"# The Chaos Emeralds won, a bit each: 1 for the first, 2, 4... 127 for the 7.\n"
		"emeralds = %u\n",
		(unsigned)arcade.xp, (unsigned)arcade.credits, (unsigned)arcade.coins,
		(unsigned)arcade.emeralds);

	for (i = 0; i < NUMOWNED; i++)
		fprintf(f, "%s = %s\n", arcade_ownednames[i], arcade.owned[i]);

	fclose(f);
}

//
// The machine's unlocks
//

// Whether one of the game's unlockables is the machine's. Characters,
// followers, colors, cups and secret maps come from its lists; of the
// rest, Time Attack is the arcade's Time Trial, and nothing else is on.
static boolean K_ArcadeOwnsUnlockable(unlockable_t *unlock)
{
	switch (unlock->type)
	{
		case SECRET_SKIN:
		{
			const INT32 s = M_UnlockableSkinNum(unlock);
			return (s >= 0 && s < numskins && K_ArcadeOwns(OWN_SKINS, skins[s]->name));
		}

		case SECRET_FOLLOWER:
		{
			const INT32 fol = M_UnlockableFollowerNum(unlock);
			return (fol >= 0 && fol < numfollowers && K_ArcadeOwns(OWN_FOLLOWERS, followers[fol].name));
		}

		case SECRET_COLOR:
		{
			const INT32 c = M_UnlockableColorNum(unlock);
			return (c > SKINCOLOR_NONE && c < numskincolors && K_ArcadeOwns(OWN_COLORS, skincolors[c].name));
		}

		case SECRET_CUP:
		{
			cupheader_t *cup = M_UnlockableCup(unlock);
			return (cup != NULL && K_ArcadeOwns(OWN_CUPS, cup->name));
		}

		case SECRET_MAP:
		{
			const UINT16 m = M_UnlockableMapNum(unlock);
			return (m < nummapheaders && mapheaderinfo[m] != NULL
				&& K_ArcadeOwns(OWN_MAPS, mapheaderinfo[m]->lumpname));
		}

		case SECRET_TIMEATTACK:
			return true;

		default:
			return false;
	}
}

// The game reads its unlocks from gamedata: while the mode is on, they are
// the machine's. The game's own are not lost -- gamedata is never written
// while the mode is on, and the game reads it again when it next starts.
//
// The characters it owns are counted in the log (I_OutputMsg: not on the
// screen), out of those the game has loaded, so that a test can see them.
static void K_ArcadeApplyUnlocks(void)
{
	UINT16 i;
	unsigned characters = 0;

	if (gamedata == NULL)
		return;

	for (i = 0; i < MAXUNLOCKABLES; i++)
	{
		gamedata->unlocked[i] = K_ArcadeOwnsUnlockable(&unlockables[i]);
		gamedata->unlockpending[i] = false;

		if (gamedata->unlocked[i] && unlockables[i].type == SECRET_SKIN)
			characters++;
	}

	// No first boot.
	gamedata->gonerlevel = GDGONER_DONE;

	I_OutputMsg("arcade: unlocks applied, %u locked character%s owned, %d character%s loaded\n",
		characters, (characters == 1) ? "" : "s", (int)numskins, (numskins == 1) ? "" : "s");
}

// The game loads its characters after the arcade starts (d_main.cpp:
// R_InitSkins comes after K_ArcadeInit), so a start with -arcade applied the
// unlocks with no character loaded yet: none of the characters to unlock
// was owned, until a level or a new follower applied them again (Gibax,
// 2026-12-13: "ca met pas les persos debloques au 1er lancement"). They are
// applied again once the characters are loaded.
static void K_ArcadeSuperSonic(boolean reveal);
static void K_ArcadeComputeLevels(void);

void K_ArcadeSkinsLoaded(void)
{
	// The prizes are all known now, the addons' with them.
	K_ArcadeComputeLevels();

	if (arcade.active)
	{
		K_ArcadeApplyUnlocks();
		// A machine already in State 6, or with the 7 Chaos Emeralds,
		// before the pack came: Super Sonic now.
		K_ArcadeSuperSonic(true);
	}
}

//
// The machine's progression (spec, 5)
//

// Each State's pool (spec, 5.3), by the game's names; State 6 is "the
// rest", whatever the machine does not own yet. The spec's State 2 names a
// "Cuckloid", which the game does not have (its Cluckoid is listed too), so
// State 2 holds 15 prizes for 16 levels and State 6 the game's 11 others.
//
// After the game's own, each State's list ends with characters of the
// RingRacersExtend pack (Gibax, 2026-12-14: "tu les places ou tu veux dans
// les states"). Without the pack they are
// not loaded and nothing draws them. With it, a State holds more prizes
// than levels: what a State does not draw goes to State 6's draws ("the
// rest"), then to the last level. Gibax moved five of them in his States sheet
// (2026-12-15): Penguinator to State 1, Modern Amy to 2, Armored Trip to 3,
// Kiryu to 4, and Lilac to State 6 (in no list: State 6 draws her).
static const char *const arcade_poolskins[NUMARCADESTATES] = {
	"ray, espio, charmy, redz, heavy, bomb, flicky, bark, bean, honey, "
		"trip, vector, penguinator",
	"shadow, blaze, silver, battlekukku, caterkiller, cluckoid, rouge, cream, chao, big, "
		"gamma, omega, heavyking, modernamy",
	"arle, ecco, aiai, jackfrost, headdy, zipp, tailsdoll, metalknuckles, vectorman, sakura, nights, "
		"ulala, beat, vyse, akira, joemusashi, miku, armoredtrip",
	"chuchu, jet, whisper, surge, tikal, chaos, "
		"reimu, selena, kiryu",
	"rappy, pulseman, billyh, gum, orta, gutbuster, maria, "
		"solbadguy, ragna, doom",
	NULL,
};

static const char *const arcade_poolcups[NUMARCADESTATES] = {
	"rr_barrier, rr_invincible, rr_emerald",
	"rr_extra, rr_s.p.b., rr_rocket, rr_aqua, rr_lightning",
	"rr_flame, rr_super, rr_egg",
	"rr_goggles, rr_timer, rr_grow, rr_chao",
	"rr_wing, rr_mega, rr_phantom, rr_flash, rr_swap, rr_shrink",
	NULL,
};

#define ARCADE_KIND(list) (1u << (list))

// Super Sonic, the pack's (Gibax, 2026-12-15: "comme hidden palace : ok
// Super Sonic s'unlock à la state 6, ou si la borne réccupère toutes les
// éméraudes du chaos"): never a level's draw; the machine keeps him once
// it reaches State 6, or once its Grand Prix have won the 7 Chaos
// Emeralds (K_ArcadeSuperSonic).
#define ARCADE_SUPERSONIC "supersonic"
#define ARCADE_SUPERSTATE 6

// The race's XP (spec, 5.2).
#define ARCADE_XP_FINISH 10
#define ARCADE_XP_TOPHALF 25
#define ARCADE_XP_WIN 50
#define ARCADE_XP_VERSUSWIN 200 // a Match Race won against another person
#define ARCADE_XP_LUCK 1000
#define ARCADE_LUCK_ODDS 100 // Machine Luck: 1 race in 100 (the spec gives no odds)
#define ARCADE_XP_GP3 100
#define ARCADE_XP_GP2 250
#define ARCADE_XP_GP1 500
#define ARCADE_XP_EMERALD 1000
#define ARCADE_XP_HOUR 100
#define ARCADE_XP_GHOST 250 // a Time Trial's ghost beaten (spec 5.2; Gibax, 2026-12-13)
#define ARCADE_XP_MEDAL 250 // a Time Trial run under the bronze time, and each medal above it (Gibax, 2026-12-13)
#define ARCADE_XP_MEDALTOP 500 // the top medal's step instead (his "diamond": the game's platinum)

// The game's grades are E to S where the spec has D to A: E gives nothing,
// S as much as A (to be confirmed).
static const UINT8 arcade_gradexp[] = {0, 5, 25, 50, 100, 100}; // E D C B A S

// The machine's list an unlockable belongs to, and its name there; NUMOWNED
// if it is none of the machine's.
static arcadeowned_t K_ArcadeListOf(unlockable_t *unlock, const char **name)
{
	switch (unlock->type)
	{
		case SECRET_SKIN:
		{
			const INT32 s = M_UnlockableSkinNum(unlock);
			if (s < 0 || s >= numskins)
				break;
			*name = skins[s]->name;
			return OWN_SKINS;
		}

		case SECRET_FOLLOWER:
		{
			const INT32 fol = M_UnlockableFollowerNum(unlock);
			if (fol < 0 || fol >= numfollowers)
				break;
			*name = followers[fol].name;
			return OWN_FOLLOWERS;
		}

		case SECRET_COLOR:
		{
			const INT32 c = M_UnlockableColorNum(unlock);
			if (c <= SKINCOLOR_NONE || c >= numskincolors)
				break;
			*name = skincolors[c].name;
			return OWN_COLORS;
		}

		case SECRET_CUP:
		{
			cupheader_t *cup = M_UnlockableCup(unlock);
			if (cup == NULL)
				break;
			*name = cup->name;
			return OWN_CUPS;
		}

		case SECRET_MAP:
		{
			const UINT16 m = M_UnlockableMapNum(unlock);
			if (m >= nummapheaders || mapheaderinfo[m] == NULL)
				break;
			*name = mapheaderinfo[m]->lumpname;
			return OWN_MAPS;
		}

		default:
			break;
	}

	return NUMOWNED;
}

// How a prize reads on the title.
static const char *K_ArcadeShownName(unlockable_t *unlock)
{
	switch (unlock->type)
	{
		case SECRET_SKIN:
			return skins[M_UnlockableSkinNum(unlock)]->realname;
		case SECRET_CUP:
			return M_UnlockableCup(unlock)->realname;
		default:
		{
			const char *name = "?";
			K_ArcadeListOf(unlock, &name);
			return name;
		}
	}
}

static UINT16 arcade_candidates[MAXUNLOCKABLES];

// The game's unlockables of some kinds, by index into arcade_candidates:
// the ones the machine does not own (or all of them, with owned), and for
// a State from 1 to 6, only the characters and cups of its pool.
static UINT16 K_ArcadeGather(UINT32 kinds, UINT8 state, boolean owned)
{
	UINT16 i, n = 0;

	for (i = 0; i < MAXUNLOCKABLES; i++)
	{
		const char *name = NULL;
		const arcadeowned_t list = K_ArcadeListOf(&unlockables[i], &name);
		const char *pool = NULL;

		if (list == NUMOWNED || !(kinds & ARCADE_KIND(list)) || name == NULL)
			continue;

		if (!owned && K_ArcadeOwns(list, name))
			continue;

		// Super Sonic is no State's draw: K_ArcadeSuperSonic gives him.
		if (state >= 1 && list == OWN_SKINS && !stricmp(name, ARCADE_SUPERSONIC))
			continue;

		if (state >= 1 && state <= NUMARCADESTATES)
		{
			if (list == OWN_SKINS)
				pool = arcade_poolskins[state - 1];
			else if (list == OWN_CUPS)
				pool = arcade_poolcups[state - 1];

			if (pool != NULL && !K_ArcadeInList(pool, name))
				continue;
		}

		arcade_candidates[n++] = i;
	}

	return n;
}

// Each State's prizes against its levels (arcade_last): the characters and
// cups to win, State 0's and Super Sonic left out, each once; State 6's are
// those in no State's list. A State with more of them than the spec's levels
// gets a level for each; without addons, the spec's 83 levels stand. Said
// in the log (I_OutputMsg), so that a test can see them.
static void K_ArcadeComputeLevels(void)
{
	UINT16 prizes[NUMARCADESTATES];
	UINT16 i, j;
	UINT32 last = 0;
	size_t s;

	memset(prizes, 0, sizeof prizes);

	for (i = 0; i < MAXUNLOCKABLES; i++)
	{
		const char *name = NULL;
		const arcadeowned_t list = K_ArcadeListOf(&unlockables[i], &name);

		if ((list != OWN_SKINS && list != OWN_CUPS) || name == NULL)
			continue;

		if (K_ArcadeInList(K_ArcadeBaseList(list), name)
			|| (list == OWN_SKINS && !stricmp(name, ARCADE_SUPERSONIC)))
			continue;

		// The same prize twice in the unlockables counts once.
		for (j = 0; j < i; j++)
		{
			const char *other = NULL;
			if (unlockables[j].type == unlockables[i].type
				&& K_ArcadeListOf(&unlockables[j], &other) == list
				&& other != NULL && !stricmp(other, name))
				break;
		}
		if (j < i)
			continue;

		for (s = 0; s < NUMARCADESTATES - 1; s++)
		{
			const char *pool = (list == OWN_SKINS) ? arcade_poolskins[s] : arcade_poolcups[s];
			if (K_ArcadeInList(pool, name))
				break;
		}

		prizes[s]++; // s == NUMARCADESTATES - 1: State 6, "the rest"
	}

	for (s = 0; s < NUMARCADESTATES; s++)
	{
		const UINT32 speclevels = arcade_states[s].last - (s ? arcade_states[s - 1].last : 0);

		last += (prizes[s] > speclevels) ? prizes[s] : speclevels;
		if (last > ARCADE_LEVELCAP)
			last = ARCADE_LEVELCAP;
		arcade_last[s] = (UINT8)last;
	}

	I_OutputMsg("arcade: %u levels, the States end at %u, %u, %u, %u, %u and %u"
		" (prizes %u, %u, %u, %u, %u, %u)\n",
		(unsigned)K_ArcadeMaxLevel(),
		(unsigned)arcade_last[0], (unsigned)arcade_last[1], (unsigned)arcade_last[2],
		(unsigned)arcade_last[3], (unsigned)arcade_last[4], (unsigned)arcade_last[5],
		(unsigned)prizes[0], (unsigned)prizes[1], (unsigned)prizes[2],
		(unsigned)prizes[3], (unsigned)prizes[4], (unsigned)prizes[5]);
}

// Adds a prize to the machine's lists, and its name to the news; whether
// it was added.
static boolean K_ArcadeGrant(UINT16 u, char *news, size_t newssize)
{
	const char *name = NULL;
	const arcadeowned_t list = K_ArcadeListOf(&unlockables[u], &name);
	char *owned;

	if (list == NUMOWNED || name == NULL || K_ArcadeOwns(list, name))
		return false;

	owned = arcade.owned[list];
	if (strlen(owned) + strlen(name) + 3 >= ARCADE_OWNEDLEN)
	{
		CONS_Alert(CONS_WARNING, "arcade: the list of %s is full, %s not added\n",
			arcade_ownednames[list], name);
		return false;
	}

	if (owned[0] != '\0')
		strlcat(owned, ", ", ARCADE_OWNEDLEN);
	strlcat(owned, name, ARCADE_OWNEDLEN);
	K_ArcadeLower(owned);

	if (news != NULL)
	{
		if (news[0] != '\0')
			strlcat(news, ", ", newssize);
		strlcat(news, K_ArcadeShownName(&unlockables[u]), newssize);
	}

	return true;
}

// One prize drawn among n candidates: its unlockable, -1 for none.
static INT16 K_ArcadeGrantOne(UINT16 n, char *news, size_t newssize)
{
	UINT16 u;

	if (n == 0)
		return -1;

	u = arcade_candidates[M_RandomKey(n)];
	return K_ArcadeGrant(u, news, newssize) ? (INT16)u : -1;
}

//
// The reveals (Gibax, 2026-12-14: "un petit écran quand tu unlock des trucs",
// "le but : montrer les unlocks facilement"): what a race, a level or a find
// gave, one screen each -- a capsule, a roulette or a shake, its explosion,
// the prize. Drawn only, by the cabinet that won it (K_ArcadeDrawReveal):
// nothing of the game, nor of a LAN game, waits on it.
//
typedef enum
{
	REVEAL_FOLLOWER, // a race's follower, new or again
	REVEAL_LEVEL,    // a level's character or cup, and color
	REVEAL_PLACE,    // a map kept for good (Hidden Palace)
	REVEAL_SECRET,   // a character kept for good (Super Sonic)
} arcaderevealkind_t;

typedef struct
{
	UINT8 kind;
	UINT8 level;   // REVEAL_LEVEL
	UINT8 tenths;  // REVEAL_FOLLOWER: one again multiplies the XP by tenths/10; 0 for a new one
	boolean all;   // REVEAL_LEVEL: the last level's everything
	INT16 prize;   // the follower's, character's or cup's, map's unlockable; -1 for none
	INT16 color;   // REVEAL_LEVEL: the color's unlockable; -1 for none
	UINT32 xp;     // REVEAL_PLACE: its XP
	boolean emeralds; // REVEAL_SECRET: won by the 7 Chaos Emeralds, else by State 6
} arcadereveal_t;

#define ARCADE_MAXREVEALS 16

static arcadereveal_t arcade_reveals[ARCADE_MAXREVEALS];
static UINT8 arcade_numreveals;
static tic_t arcade_revealstart;  // I_GetTime() of the first one's start; 0 while it waits
static INT32 arcade_revealstep;   // the roulette's last picture, for its tick
static UINT8 arcade_revealsounds; // 1: the explosion sounded; 2: the prize's jingle too
static boolean arcade_revealshots; // the test's screenshots (arcaderevealtest shots)
static boolean arcade_revealtitleshot; // the test's first: the bare title, its reveals waiting
static tic_t arcade_titleseen;    // when that title was first seen
static UINT8 arcade_revealshot;   // the current one's screenshots taken

static boolean K_ArcadeRevealOn(void);
static void K_ArcadeRevealSkip(void);

static void K_ArcadeRevealAdd(const arcadereveal_t *r)
{
	if (arcade_numreveals >= ARCADE_MAXREVEALS)
	{
		CONS_Printf("arcade: %u reveals waiting, this one not shown (it is won all the same)\n",
			(unsigned)arcade_numreveals);
		return;
	}

	arcade_reveals[arcade_numreveals++] = *r;
}

// Super Sonic, once the machine is in State 6 or holds the 7 Chaos
// Emeralds, and does not own him yet: kept for good, shown with reveal.
// Nothing without the pack (no such character loaded).
static void K_ArcadeSuperSonic(boolean reveal)
{
	UINT8 level, state;
	UINT32 into, cost;
	boolean emeralds;
	UINT16 u;

	K_ArcadeLevelForXP(arcade.xp, &level, &state, &into, &cost);
	emeralds = ((arcade.emeralds & ARCADE_ALLCHAOS) == ARCADE_ALLCHAOS);

	if ((state < ARCADE_SUPERSTATE && !emeralds) || K_ArcadeOwns(OWN_SKINS, ARCADE_SUPERSONIC))
		return;

	for (u = 0; u < MAXUNLOCKABLES; u++)
	{
		const char *name = NULL;
		if (K_ArcadeListOf(&unlockables[u], &name) == OWN_SKINS
			&& name != NULL && !stricmp(name, ARCADE_SUPERSONIC))
			break;
	}

	if (u == MAXUNLOCKABLES || !K_ArcadeGrant(u, NULL, 0))
		return;

	K_ArcadeApplyUnlocks();
	K_ArcadeSaveDat();
	CONS_Printf("arcade: Super Sonic kept for good (%s)\n",
		emeralds ? "the 7 Chaos Emeralds" : "State 6");

	if (reveal)
	{
		arcadereveal_t r = {REVEAL_SECRET, 0, 0, false, -1, -1, 0, false};
		r.prize = (INT16)u;
		r.emeralds = emeralds;
		K_ArcadeRevealAdd(&r);
	}
}

// Each level reached (spec, 5.1): one character or cup from the State's
// pool -- from the next States' if it is empty, in their order -- and one
// color. The last level (83, more with addons: K_ArcadeComputeLevels) gives
// all that is left, the secret maps with it.
static void K_ArcadeLevelUp(UINT8 from, UINT8 to)
{
	char news[sizeof arcade.news];
	UINT8 lvl;

	news[0] = '\0';

	for (lvl = from + 1; lvl <= to; lvl++)
	{
		if (lvl >= K_ArcadeMaxLevel())
		{
			const UINT16 n = K_ArcadeGather(ARCADE_KIND(OWN_SKINS) | ARCADE_KIND(OWN_CUPS)
				| ARCADE_KIND(OWN_COLORS) | ARCADE_KIND(OWN_MAPS), 0, false);
			UINT16 i;

			arcadereveal_t r = {REVEAL_LEVEL, 0, 0, true, -1, -1, 0, false};

			for (i = 0; i < n; i++)
				K_ArcadeGrant(arcade_candidates[i], NULL, 0);
			strlcpy(news, "EVERYTHING", sizeof news);

			r.level = K_ArcadeMaxLevel();
			K_ArcadeRevealAdd(&r);
			break;
		}

		{
			arcadereveal_t r = {REVEAL_LEVEL, 0, 0, false, -1, -1, 0, false};
			UINT8 s = K_ArcadeStateOfLevel(lvl);
			UINT16 n = 0;

			for (; s <= NUMARCADESTATES && n == 0; s++)
				n = K_ArcadeGather(ARCADE_KIND(OWN_SKINS) | ARCADE_KIND(OWN_CUPS), s, false);

			r.level = lvl;
			r.prize = K_ArcadeGrantOne(n, news, sizeof news);
			r.color = K_ArcadeGrantOne(K_ArcadeGather(ARCADE_KIND(OWN_COLORS), 0, false), news, sizeof news);

			if (r.prize >= 0 || r.color >= 0)
				K_ArcadeRevealAdd(&r);
		}
	}

	snprintf(arcade.news, sizeof arcade.news, "LVL %u!  %s", (unsigned)to, news);
	CONS_Printf("arcade: level %u reached (from %u): %s\n", (unsigned)to, (unsigned)from, news);
	K_ArcadeSuperSonic(true);
	S_StartSound(NULL, sfx_kc42);

	K_ArcadeApplyUnlocks();
}

static void K_ArcadeAddXP(UINT32 amount)
{
	UINT8 before, after, state;
	UINT32 into, cost;

	if (amount == 0)
		return;

	K_ArcadeLevelForXP(arcade.xp, &before, &state, &into, &cost);
	arcade.xp = (arcade.xp > UINT32_MAX - amount) ? UINT32_MAX : arcade.xp + amount;
	K_ArcadeLevelForXP(arcade.xp, &after, &state, &into, &cost);

	if (after > before)
		K_ArcadeLevelUp(before, after);

	K_ArcadeSaveDat();
}

// Whether a game of the session is being played: not a demo, not the title.
static boolean K_ArcadeInSession(void)
{
	return (arcade.active && arcade.phase == ARCADE_FLOW && !demo.playback);
}

// A Grand Prix's levels (Gibax, 2026-12-13): its bots only, the speed stays
// Gear 2 (spec 3), and an XP multiplier, in halves. The game's three bot
// starts (K_BotStartingDifficulty: 3, 6, 9), then its Master bots (all at
// MAX, never raised: grandprixinfo.masterbots).
#define ARCADE_GPLEVELS 4

static const struct
{
	const char *name;
	const char *bots;
	const char *times;
	UINT8 halves;
} arcade_gplevels[ARCADE_GPLEVELS] = {
	{"LV.1", "EASY BOTS",   "XP x1",   2},
	{"LV.2", "NORMAL BOTS", "XP x1.5", 3},
	{"LV.3", "HARD BOTS",   "XP x2",   4},
	{"LV.4", "MASTER BOTS", "XP x3",   6},
};

static UINT32 K_ArcadeGrandPrixXP(UINT32 xp)
{
	const UINT8 lv = (arcade.gplevel < ARCADE_GPLEVELS) ? arcade.gplevel : 0;
	return (xp * arcade_gplevels[lv].halves) / 2;
}

// M_StartCup, the Grand Prix just set up from the menu's dummies: the
// arcade's speed, and its Master bots.
void K_ArcadeGrandPrixStart(void)
{
	if (!K_ArcadeInSession())
		return;

	grandprixinfo.gamespeed = KARTSPEED_NORMAL;
	grandprixinfo.masterbots = (arcade.gplevel == ARCADE_GPLEVELS - 1);
}

// K_BotStartingDifficulty: the bots start from the level, not the speed.
// The arcade's Grand Prix is this cabinet's alone (not over the LAN): the
// level is read here, on the one machine that plays it.
SINT8 K_ArcadeGrandPrixBots(SINT8 speed)
{
	if (!K_ArcadeInSession() || !grandprixinfo.gp)
		return speed;

	return (SINT8)min(arcade.gplevel, KARTSPEED_HARD);
}

void K_ArcadeRoundEnd(void)
{
	UINT32 xp = 0;
	UINT8 i, racers = 0, people = 0, finished = 0;

	if (!K_ArcadeInSession())
		return;

	for (i = 0; i < MAXPLAYERS; i++)
	{
		if (!playeringame[i] || players[i].spectator)
			continue;
		racers++;
		if (!players[i].bot)
			people++;
	}

	// Each of this cabinet's players who saw the race through.
	for (i = 0; i <= splitscreen; i++)
	{
		const UINT8 pnum = g_localplayers[i];
		player_t *p = &players[pnum];

		if (!playeringame[pnum] || p->spectator || !p->exiting || (p->pflags & PF_NOCONTEST))
			continue;

		finished++;
		xp += ARCADE_XP_FINISH;

		if (p->position <= (racers + 1) / 2)
			xp += ARCADE_XP_TOPHALF;

		if (p->position == 1)
		{
			xp += ARCADE_XP_WIN;
			if (people >= 2 && !grandprixinfo.gp && !modeattacking)
				xp += ARCADE_XP_VERSUSWIN;
		}

		if (grandprixinfo.gp && p->tally.rank >= GRADE_E && p->tally.rank <= GRADE_S)
			xp += arcade_gradexp[p->tally.rank];
	}

	if (finished == 0)
		return;

	if (M_RandomKey(ARCADE_LUCK_ODDS) == 0)
	{
		xp += ARCADE_XP_LUCK;
		CONS_Printf("arcade: Machine Luck!\n");
	}

	// A finished race draws a follower; one the machine already has
	// multiplies the race's XP by 1.1 to 1.5 (the gacha, spec 5.2).
	{
		const UINT16 n = K_ArcadeGather(ARCADE_KIND(OWN_FOLLOWERS), 0, true);

		if (n > 0)
		{
			const UINT16 u = arcade_candidates[M_RandomKey(n)];
			const char *name = NULL;

			K_ArcadeListOf(&unlockables[u], &name);

			arcadereveal_t r = {REVEAL_FOLLOWER, 0, 0, false, -1, -1, 0, false};

			r.prize = (INT16)u;

			if (name != NULL && K_ArcadeOwns(OWN_FOLLOWERS, name))
			{
				const UINT32 tenths = 11 + (UINT32)M_RandomKey(5);
				CONS_Printf("arcade: follower %s again: XP x%u.%u\n", name,
					(unsigned)(tenths / 10), (unsigned)(tenths % 10));
				xp = (xp * tenths) / 10;
				r.tenths = (UINT8)tenths;
				K_ArcadeRevealAdd(&r);
			}
			else if (name != NULL)
			{
				CONS_Printf("arcade: new follower %s\n", name);
				K_ArcadeGrant(u, NULL, 0);
				K_ArcadeApplyUnlocks();
				K_ArcadeRevealAdd(&r);
			}
		}
	}

	if (grandprixinfo.gp)
		xp = K_ArcadeGrandPrixXP(xp);

	CONS_Printf("arcade: +%u XP for the race (%u of this cabinet's players finished)\n",
		(unsigned)xp, (unsigned)finished);
	K_ArcadeAddXP(xp);
}

void K_ArcadeGrandPrixEnd(UINT8 emerald)
{
	UINT32 xp = 0;

	if (!K_ArcadeInSession() || !grandprixinfo.gp)
		return;

	switch (grandprixinfo.rank.position)
	{
		case 1: xp = ARCADE_XP_GP1; break;
		case 2: xp = ARCADE_XP_GP2; break;
		case 3: xp = ARCADE_XP_GP3; break;
		default: break;
	}

	if (grandprixinfo.rank.specialWon)
		xp += ARCADE_XP_EMERALD;

	xp = K_ArcadeGrandPrixXP(xp);

	CONS_Printf("arcade: +%u XP for the Grand Prix (place %u%s)\n", (unsigned)xp,
		(unsigned)grandprixinfo.rank.position, grandprixinfo.rank.specialWon ? ", the emerald" : "");

	// A Chaos Emerald the machine did not have: kept, for Super Sonic.
	if (grandprixinfo.rank.specialWon && emerald >= 1 && emerald <= 7
		&& !(arcade.emeralds & (1u << (emerald - 1))))
	{
		UINT8 i, have = 0;

		arcade.emeralds |= (UINT8)(1u << (emerald - 1));
		for (i = 0; i < 7; i++)
			have += (arcade.emeralds >> i) & 1;
		CONS_Printf("arcade: Chaos Emerald %u won, the machine has %u of 7\n",
			(unsigned)emerald, (unsigned)have);
		K_ArcadeSaveDat();
	}

	K_ArcadeAddXP(xp);
	K_ArcadeSuperSonic(true);
}

// +100 XP an hour the machine is on (spec, 5.2), counted on the real clock.
static void K_ArcadeUptime(void)
{
	static tic_t last = 0, acc = 0;
	const tic_t now = I_GetTime();

	if (last != 0 && now > last)
		acc += now - last;
	last = now;

	if (acc >= 3600*TICRATE)
	{
		acc -= 3600*TICRATE;
		CONS_Printf("arcade: an hour on, +%u XP\n", (unsigned)ARCADE_XP_HOUR);
		K_ArcadeAddXP(ARCADE_XP_HOUR);
	}
}

//
// The race's timer (spec, 3): one for each player, Time Over at 0. Gibax,
// 2026-12-13: each checkpoint passed gives seconds (instead of 99 again at
// each lap: 35, then 30 and an arcade.ini setting, timer_checkpoint, the
// netvar arcade_checkpoint), and the timer goes past 99 with them; it shows 99 at most,
// until it is back under (98, 97...). Then, 99 being too easy to keep: 60
// at the start, and one of its seconds every 1.1 real seconds (the spec's
// 1.2 before), then every real second (1.0). A checkpoint is the game's
// grading point: each checkpoint of the lap and its line
// (K_CheckpointCrossAward).
//
// The timer is in the player (arcadetimer, arcadepoints), in the net save:
// a LAN race's cabinets all count every player's, a cabinet that joins gets
// them, and a rollback puts them back with the rest (Gibax, 2026-12-13: the
// timer in Match Race too, and in its duels; a Match Race is a netgame).
// It counts half tics (1.1 s was 38.5 tics); a second is 70 of them.
//

#define ARCADE_TIMERSECOND (TICRATE * 2) // 70 half tics: 1.0 s
#define ARCADE_TIMERSTARTSECONDS 60
#define ARCADE_TIMERSTART (ARCADE_TIMERSTARTSECONDS * ARCADE_TIMERSECOND)

// Races only (not Battle, not the bonus or Sealed Star rounds, not Time
// Trial, which keeps the game's own clock), people only (a bot has no
// credit), and never in a demo: a demo recorded without the timer would
// play differently with it. In a netgame, every cabinet runs it for every
// player, in the game's tic: they are all arcade cabinets in a session.
static boolean K_ArcadeTimerRuns(const player_t *player)
{
	return (K_ArcadeInSession() && gamestate == GS_LEVEL && gametype == GT_RACE
		&& !modeattacking && !player->bot && !player->spectator);
}

static void K_ArcadeAttackThink(player_t *player);

// The timer's events, in the log only (I_OutputMsg: the log file and the
// standard output, not the console on the screen), so that a test can be
// read without the player's memory of the HUD (2026-12-13): the start,
// each checkpoint's seconds, the time over, with the player and the
// leveltime. The time in tenths of the timer's seconds, rounded up as the
// HUD rounds its seconds; "99 shown" past 99. A few lines a lap, none in
// the tics between.
static void K_ArcadeTimerLog(size_t n, const player_t *player, const char *what)
{
	const UINT32 tenths = (player->arcadetimer * 10 + ARCADE_TIMERSECOND - 1) / ARCADE_TIMERSECOND;

	I_OutputMsg("arcade_timer: P%u, leveltime %u: %s, now %u.%u s%s\n",
		(unsigned)(n + 1), (unsigned)leveltime, what,
		(unsigned)(tenths / 10), (unsigned)(tenths % 10),
		(player->arcadetimer > 99 * ARCADE_TIMERSECOND) ? " (99 shown)" : "");
}

// Hidden Palace (Gibax, 2026-12-14: "tu garde l'unlock si tu vas UNE fois, et
// tu offres un bonus de 1000 XP"). The game unlocks it -- its unlockable 761,
// LEAP OF FAITH -- for a Grand Prix that finds it and finishes it; the
// arcade owns maps from its own list, which only the last level fills. A player of
// this cabinet who starts a race there keeps it: the map joins the machine's
// list, and the machine's XP gets 1000, the one time.
#define ARCADE_HIDDENPALACE "RR_HIDDENPALACE"
#define ARCADE_XP_HIDDENPALACE 1000

static void K_ArcadeHiddenPalace(const player_t *player)
{
	const INT32 m = gamemap - 1;
	UINT16 u;

	if (m < 0 || m >= nummapheaders || mapheaderinfo[m] == NULL
		|| mapheaderinfo[m]->lumpname == NULL
		|| stricmp(mapheaderinfo[m]->lumpname, ARCADE_HIDDENPALACE)
		|| !P_IsMachineLocalPlayer(player)
		|| K_ArcadeOwns(OWN_MAPS, ARCADE_HIDDENPALACE))
		return;

	for (u = 0; u < MAXUNLOCKABLES; u++)
	{
		const char *name = NULL;
		if (K_ArcadeListOf(&unlockables[u], &name) == OWN_MAPS
			&& name != NULL && !stricmp(name, ARCADE_HIDDENPALACE))
			break;
	}

	if (u == MAXUNLOCKABLES)
	{
		CONS_Alert(CONS_WARNING, "arcade: %s is no unlockable of the game's, not kept\n", ARCADE_HIDDENPALACE);
		return;
	}

	K_ArcadeGrant(u, NULL, 0);
	K_ArcadeApplyUnlocks();
	CONS_Printf("arcade: Hidden Palace found, kept for good: +%u XP\n", (unsigned)ARCADE_XP_HIDDENPALACE);
	{
		arcadereveal_t r = {REVEAL_PLACE, 0, 0, false, -1, -1, ARCADE_XP_HIDDENPALACE, false};
		r.prize = (INT16)u;
		K_ArcadeRevealAdd(&r);
	}
	K_ArcadeAddXP(ARCADE_XP_HIDDENPALACE);
}

void K_ArcadeRaceTimerThink(player_t *player)
{
	const size_t n = (size_t)(player - players);

	// A Time Attack has its five minutes instead.
	if (modeattacking != ATTACKING_NONE)
	{
		K_ArcadeAttackThink(player);
		return;
	}

	if (n >= MAXPLAYERS || !K_ArcadeTimerRuns(player))
		return;

	// Full before the start.
	if (leveltime < starttime)
	{
		player->arcadetimer = ARCADE_TIMERSTART;
		player->arcadepoints = player->gradingpointnum;
		return;
	}

	if (player->exiting || (player->pflags & PF_NOCONTEST))
		return;

	if (leveltime == starttime)
	{
		K_ArcadeTimerLog(n, player, "the start");
		K_ArcadeHiddenPalace(player);
	}

	// No timer yet after the start (a player who came in later, a reborn
	// that cleared it): the start's. One that ran out is a time over above.
	if (player->arcadetimer == 0)
	{
		player->arcadetimer = ARCADE_TIMERSTART;
		player->arcadepoints = player->gradingpointnum;
		K_ArcadeTimerLog(n, player, "the start's, none yet");
	}

	// Each checkpoint passed since the last tic: its seconds. A count gone
	// down (a new level) gives none.
	if (player->gradingpointnum > player->arcadepoints)
	{
		const UINT16 passed = (UINT16)(player->gradingpointnum - player->arcadepoints);
		const UINT32 seconds = (UINT32)passed * (UINT32)cv_arcadecheckpoint.value;
		player->arcadetimer += seconds * ARCADE_TIMERSECOND;
		K_ArcadeTimerLog(n, player, va("checkpoint +%u s", (unsigned)seconds));
	}
	player->arcadepoints = player->gradingpointnum;

	// A tic is two of its halves.
	player->arcadetimer = (player->arcadetimer > 2) ? (player->arcadetimer - 2) : 0;

	if (player->arcadetimer == 0)
	{
		K_ArcadeTimerLog(n, player, "time over");
		CONS_Printf("arcade: time over for player %u\n", (unsigned)(n + 1));
		P_DoTimeOver(player);
	}
}

INT32 K_ArcadeRaceTimerSeconds(const player_t *player)
{
	const size_t n = (size_t)(player - players);

	if (player == NULL || n >= MAXPLAYERS || !K_ArcadeTimerRuns(player)
		|| player->exiting || (player->pflags & PF_NOCONTEST))
		return -1;

	if (leveltime < starttime || player->arcadetimer == 0)
		return ARCADE_TIMERSTARTSECONDS;

	// Never more than 99 shown, however much is banked.
	return (INT32)min(99, (player->arcadetimer + ARCADE_TIMERSECOND - 1) / ARCADE_TIMERSECOND);
}

//
// Maps whose laps the arcade changes (Gibax, 2026-12-13: Death Egg Zone in
// one lap, not three), in a session's races: Grand Prix, Match Race, their
// duels. Not its Time Attack, whose medal times and records are the game's,
// over the game's laps. Every cabinet of a LAN race counts the same, and a
// joining one gets the race's laps with the net save (numlaps).
//

static const struct
{
	const char *map;
	UINT8 laps;
} arcade_maplaps[] = {
	{"RR_DEATHEGG", 1},
};

UINT8 K_ArcadeLapCount(INT16 mapNum, UINT8 laps)
{
	size_t i;

	if (!K_ArcadeInSession() || modeattacking != ATTACKING_NONE
		|| mapNum < 0 || mapNum >= nummapheaders || mapheaderinfo[mapNum] == NULL
		|| mapheaderinfo[mapNum]->lumpname == NULL)
		return laps;

	for (i = 0; i < sizeof arcade_maplaps / sizeof *arcade_maplaps; i++)
	{
		if (!stricmp(mapheaderinfo[mapNum]->lumpname, arcade_maplaps[i].map))
		{
			CONS_Printf("arcade: %s in %u lap%s\n", arcade_maplaps[i].map,
				(unsigned)arcade_maplaps[i].laps, (arcade_maplaps[i].laps == 1) ? "" : "s");
			return arcade_maplaps[i].laps;
		}
	}

	return laps;
}

//
// The Time Attack (Gibax, 2026-12-10): five minutes on the map, from its
// first run. In them, a run can be retried as often as the player likes, a
// finished one too, and a run that ends starts the next one; when they are
// up, the run at hand ends (the game's time over) and the game with it.
//

// The game tics of the Time Attack's own player; nothing in a demo.
static void K_ArcadeAttackThink(player_t *player)
{
	if (!K_ArcadeInSession() || gamestate != GS_LEVEL
		|| player != &players[g_localplayers[0]] || player->spectator)
		return;

	if (!arcade.attacking)
	{
		arcade.attacking = true;
		arcade.attackleft = ARCADE_ATTACKTIME;
		CONS_Printf("arcade: Time Attack, %u minutes on the map\n", (unsigned)(ARCADE_ATTACKTIME / (60*TICRATE)));
	}

	if (arcade.attackleft > 0 && --arcade.attackleft == 0)
		CONS_Printf("arcade: Time Attack, the time on the map is up\n");

	if (arcade.attackleft == 0 && !player->exiting && !(player->pflags & PF_NOCONTEST))
		P_DoTimeOver(player);
}

boolean K_ArcadeAttackAgain(void)
{
	if (!K_ArcadeInSession() || !arcade.attacking || arcade.attackleft == 0
		|| netgame || !Playing())
		return false;

	CONS_Printf("arcade: Time Attack, another run (%u s left)\n",
		(unsigned)((arcade.attackleft + TICRATE - 1) / TICRATE));

	// The game's own retry (the pause menu's, the Quick Retry's).
	M_TryAgain(0);
	return true;
}

// A Time Attack run beat the map's best time with this character (the
// game's NEW RECORD TIME!, G_UpdateRecordReplays), over a best that was
// there: its ghost, this cabinet's or a player's (spec 5.2). A first time
// on a map, with nothing to beat, is a record but no ghost beaten.
void K_ArcadeTimeRecordBeaten(void)
{
	if (!K_ArcadeInSession() || !arcade.attacking)
		return;

	CONS_Printf("arcade: Time Attack, a ghost beaten: +%u XP\n", (unsigned)ARCADE_XP_GHOST);
	K_ArcadeAddXP(ARCADE_XP_GHOST);
}

// Each run under a medal's time, every time (Gibax, 2026-12-13: "each time
// you do better than the bronze time, after too"): 250 XP for bronze, 250
// more for each medal above it, 500 for the top one -- bronze 250, silver
// 500, gold 750, platinum 1250. The game's medals are its automedal times
// (p_setup.cpp, from the map's staff ghosts; best first, platinum to
// bronze), won at or under the time (M_CheckLevelEmblems); a map with no
// staff ghost has times no run makes (1 to 4 tics).
void K_ArcadeTimeAttackRun(INT16 map, tic_t time)
{
	static const char *const medals[4] = {"platinum", "gold", "silver", "bronze"};
	UINT32 xp;
	UINT8 i;

	if (!K_ArcadeInSession() || !arcade.attacking || time == UINT32_MAX
		|| map < 0 || map >= nummapheaders || mapheaderinfo[map] == NULL)
		return;

	for (i = 0; i < 4; i++)
	{
		if (time <= mapheaderinfo[map]->automedaltime[i])
			break;
	}

	if (i == 4)
		return;

	// The medals from bronze up to this one, platinum's step its own.
	xp = (4 - max(i, 1)) * ARCADE_XP_MEDAL;
	if (i == 0)
		xp += ARCADE_XP_MEDALTOP;

	CONS_Printf("arcade: Time Attack, under the %s time: +%u XP\n", medals[i], (unsigned)xp);
	K_ArcadeAddXP(xp);
}

boolean K_ArcadeAllowsRetry(void)
{
	// The game's blockreset keeps a new best time from a stray press; the
	// arcade keeps no record (nothing of the game's data is written).
	return (!arcade.attacking || arcade.attackleft > 0);
}

INT32 K_ArcadeAttackSecondsLeft(void)
{
	if (!K_ArcadeInSession() || !arcade.attacking || modeattacking == ATTACKING_NONE)
		return -1;

	return (INT32)((arcade.attackleft + TICRATE - 1) / TICRATE);
}

//
// The mode
//

static void K_ArcadeMapVote_f(void);

// What a session leaves behind, cleared when it starts and when it ends.
static void K_ArcadeClearSession(void)
{
	arcade.continuing = CONTINUE_NONE;
	arcade.continuepos = 0;
	arcade.votepending = false;
	arcade.attacking = false;
	arcade.attackleft = 0;
	arcade.gplevel = 1; // the bots the arcade's Grand Prix had before its levels
}

static void K_ArcadeToTitle(void)
{
	arcade.phase = ARCADE_TITLE;
	arcade.stage = STAGE_NONE;
	arcade.pendingstart = arcade.pendingtest = false;
	K_ArcadeClearSession();
}

// The arcade's netgames run the game's own netcode, not WORLDWIDE's
// (Gibax, 2026-12-13: "desactive le mode worldwide"): no corrections, no
// prediction, and its timer counted on every cabinet tic for tic. Set with
// nobody connected (its callback refuses a change under connected players,
// and is not called here), never saved: the arcade writes no config, and
// NORMAL GAME reads the game's back (K_ArcadeToNormalGame).
static void K_ArcadeStockNetcode(void)
{
	if (cv_worldwide.value == 0)
		return;

	CV_StealthSet(&cv_worldwide, "Off");
	CONS_Printf("arcade: worldwide off, the game's own netcode\n");
}

// The race timer's seconds for a checkpoint, from this cabinet's ini: its
// own games', and those it hosts (set before its server starts, so that a
// joining cabinet gets it with the netvars). A joined cabinet counts with
// its host's until it leaves.
static void K_ArcadeShareTimer(void)
{
	if (cv_arcadecheckpoint.value != arcade.timercheckpoint)
		CV_StealthSetValue(&cv_arcadecheckpoint, arcade.timercheckpoint);
}

// No antigrief in the arcade's netgames (Gibax, 2026-12-14: "desactive le
// car le timer fait ce taff"). The game's own made a cabinet nobody drove
// spectate after its 30 s standing still (P_CheckRaceGriefing, from two
// people in a race), before its timer could run out. The timer ends an idle
// run on its own. Only the server sends that spectate, so the host's value is
// the one that counts. The arcade writes no config, so this Off is never
// saved: NORMAL GAME's config brings the game's value back.
static void K_ArcadeNoAntigrief(void)
{
	if (cv_antigrief.value == 0)
		return;

	CV_StealthSet(&cv_antigrief, "Off");
	CONS_Printf("arcade: antigrief off, the timer ends an idle run\n");
}

// The cabinet's default voice (Gibax, 2026-12-14: "permettre de définir le
// default dub du jeu"): the game's voicelanguage, which every pilot speaks
// with when the players do not choose (voice_choice = default), and bots and
// menus always. Never saved: the arcade writes no config.
static void K_ArcadeDefaultVoice(void)
{
	if (arcade.voice[0] == '\0' || !stricmp(cv_voicelanguage.string, arcade.voice))
		return;

	CV_StealthSet(&cv_voicelanguage, arcade.voice);
	CONS_Printf("arcade: the default voice is %s\n", cv_voicelanguage.string);
}

// No screen tilting by default (Gibax, 2026-12-14: "par défaut en arcade
// mode, pas de tilting screen"), screen_tilt in arcade.ini. Never saved:
// the arcade writes no config.
static void K_ArcadeScreenTilt(void)
{
	if (!!cv_tilting.value == arcade.screentilt)
		return;

	CV_StealthSet(&cv_tilting, arcade.screentilt ? "On" : "Off");
	CONS_Printf("arcade: screen tilting %s\n", arcade.screentilt ? "on" : "off");
}

boolean K_ArcadeVoiceChoice(void)
{
	return (!arcade.active || arcade.voicechoice);
}

static void K_ArcadeTurnOn(void)
{
	arcade.active = true;
	K_ArcadeStockNetcode();
	K_ArcadeShareTimer();
	K_ArcadeNoAntigrief();
	K_ArcadeDefaultVoice();
	K_ArcadeScreenTilt();
	K_ArcadeToTitle();
	K_ArcadeWriteDefaultIni();
	K_ArcadeApplyUnlocks();
	CONS_Printf("Arcade mode on\n");
}

static void K_ArcadeLobby_f(void);
static void K_ArcadeJoined_f(void);
static void Got_ArcadeCmd(const UINT8 **cp, INT32 playernum);

// The reveals' test (2026-12-14, for Gibax to see them): one of each in
// the queue, nothing won -- a new follower, one again, a level's character
// and color, a level's cup and color, a color alone, Hidden Palace, the last
// level's everything. With "shots", the game's screenshots: first the bare
// title (its logo, PRESS START and the credits), then three of each reveal
// -- its capsule, its explosion, its prize. A command line can give it:
// +arcaderevealtest shots.
static INT16 K_ArcadeFirstUnlockable(arcadeowned_t list, const char *want)
{
	UINT16 u;

	for (u = 0; u < MAXUNLOCKABLES; u++)
	{
		const char *name = NULL;
		if (K_ArcadeListOf(&unlockables[u], &name) == list && name != NULL
			&& (want == NULL || !stricmp(name, want)))
			return (INT16)u;
	}

	return (want != NULL) ? K_ArcadeFirstUnlockable(list, NULL) : -1;
}

static void K_ArcadeRevealTest_f(void)
{
	const INT16 fol = K_ArcadeFirstUnlockable(OWN_FOLLOWERS, NULL);
	const INT16 skin = K_ArcadeFirstUnlockable(OWN_SKINS, "shadow");
	const INT16 cup = K_ArcadeFirstUnlockable(OWN_CUPS, NULL);
	const INT16 col = K_ArcadeFirstUnlockable(OWN_COLORS, NULL);
	const INT16 map = K_ArcadeFirstUnlockable(OWN_MAPS, ARCADE_HIDDENPALACE);
	const INT16 supersonic = K_ArcadeFirstUnlockable(OWN_SKINS, ARCADE_SUPERSONIC);
	const UINT8 before = arcade_numreveals;
	arcadereveal_t r;

	if (!arcade.active)
	{
		CONS_Printf("arcaderevealtest: the arcade mode is off\n");
		return;
	}

	arcade_revealshots = (COM_Argc() > 1 && !stricmp(COM_Argv(1), "shots"));
	arcade_revealtitleshot = arcade_revealshots;
	arcade_titleseen = 0;

	if (fol >= 0)
	{
		arcadereveal_t f = {REVEAL_FOLLOWER, 0, 0, false, -1, -1, 0, false};
		f.prize = fol;
		K_ArcadeRevealAdd(&f);
		f.tenths = 13;
		K_ArcadeRevealAdd(&f);
	}

	memset(&r, 0, sizeof r);
	r.kind = REVEAL_LEVEL;
	r.color = col;

	r.level = 12;
	r.prize = skin;
	K_ArcadeRevealAdd(&r);

	r.level = 13;
	r.prize = cup;
	K_ArcadeRevealAdd(&r);

	r.level = 14;
	r.prize = -1;
	K_ArcadeRevealAdd(&r);

	if (map >= 0)
	{
		arcadereveal_t m = {REVEAL_PLACE, 0, 0, false, -1, -1, ARCADE_XP_HIDDENPALACE, false};
		m.prize = map;
		K_ArcadeRevealAdd(&m);
	}

	// Super Sonic's, both ways, with the pack (without it the first
	// character would stand in for him).
	if (supersonic >= 0 && unlockables[supersonic].type == SECRET_SKIN
		&& M_UnlockableSkinNum(&unlockables[supersonic]) >= 0
		&& M_UnlockableSkinNum(&unlockables[supersonic]) < numskins
		&& !stricmp(skins[M_UnlockableSkinNum(&unlockables[supersonic])]->name, ARCADE_SUPERSONIC))
	{
		arcadereveal_t s = {REVEAL_SECRET, 0, 0, false, -1, -1, 0, false};
		s.prize = supersonic;
		K_ArcadeRevealAdd(&s);
		s.emeralds = true;
		K_ArcadeRevealAdd(&s);
	}

	r.level = K_ArcadeMaxLevel();
	r.all = true;
	r.color = -1;
	K_ArcadeRevealAdd(&r);

	CONS_Printf("arcaderevealtest: %u reveals queued, nothing won%s\n",
		(unsigned)(arcade_numreveals - before), arcade_revealshots ? ", the bare title's screenshot, then 3 of each" : "");
}

static void K_ArcadeControlsTest_f(void);

void K_ArcadeInit(void)
{
	memset(&arcade, 0, sizeof arcade);

	arcade.freeplay = true;
	arcade.coinspercredit = 1;
	arcade.botlevel = 0;
	arcade.players = 8;
	arcade.botstogether = true;
	arcade.voicechoice = true;
	arcade.voice[0] = '\0';
	arcade.screentilt = false;
	arcade.saturnpad = true;
	arcade.timercheckpoint = 30;
	K_ArcadeParseKeys("start_keys", ARCADE_DEFAULT_START, &arcade.start);
	K_ArcadeParseKeys("coin_keys", ARCADE_DEFAULT_COIN, &arcade.coin);
	K_ArcadeParseKeys("test_keys", ARCADE_DEFAULT_TEST, &arcade.test);
	strlcpy(arcade.code, ARCADE_DEFAULT_CODE, sizeof arcade.code);
	// The owned lists start empty: State 0 is owned without them
	// (K_ArcadeOwns), they hold what the levels win.

	// Read even with the mode off: its code turns it on.
	K_ArcadeReadPairs(ARCADE_INI, K_ArcadeApplyIni);
	K_ArcadeReadPairs(ARCADE_DAT, K_ArcadeApplyDat);

	COM_AddCommand("arcademapvote", K_ArcadeMapVote_f);
	COM_AddCommand("arcadelobby", K_ArcadeLobby_f);
	COM_AddCommand("arcadejoined", K_ArcadeJoined_f);
	COM_AddCommand("arcaderevealtest", K_ArcadeRevealTest_f);
	COM_AddCommand("arcadecontrolstest", K_ArcadeControlsTest_f);
	RegisterNetXCmd(XD_ARCADE, Got_ArcadeCmd);

	if (M_CheckParm("-arcade"))
		K_ArcadeTurnOn();
}

boolean K_ArcadeActive(void)
{
	return arcade.active;
}

boolean K_ArcadeHoldsTitle(void)
{
	return (arcade.active && arcade.phase == ARCADE_SERVICE);
}

boolean K_ArcadeTryCode(const char *password)
{
	if (arcade.active || arcade.code[0] == '\0' || strcmp(password, arcade.code))
		return false;

	// What the game had not written yet is written now: from here on,
	// nothing of the game's own is.
	G_SaveGameData();
	PR_SaveProfiles();
	M_SaveConfig(NULL);

	K_ArcadeTurnOn();
	S_StartSound(NULL, sfx_kc42);

	// The menus close for good: back to the title, the arcade's now.
	M_ClearMenus(true);
	return true;
}

static void K_ArcadeQuit(void)
{
	K_ArcadeSaveDat();
	CONS_Printf("arcade: quitting; the game starts as itself next time\n");
	I_Quit();
}

// NORMAL GAME, on the service screen (Gibax, 2026-12-13; spec 6: back to
// Ring Racers as it is), from the title. The arcade turns off, and what it
// changed in the game's memory comes back from the game's own files, which
// it never writes (G_SaveGameData, PR_SaveProfiles, M_SaveConfig): the
// unlocks, records and stats (the game data: the arcade's own unlocks would
// be saved over the player's otherwise), the saved settings a session
// changes -- names, characters, last profiles -- (the config), and the
// title's profile, as the game applies it when it starts (d_main.cpp).
// The game itself has no way to restart.
static void K_ArcadeToNormalGame(void)
{
	char cmd[MAX_WADPATH + 32];

	K_ArcadeSaveDat();
	K_ArcadeToTitle();
	arcade.active = false;
	arcade_numreveals = 0;
	arcade_revealstart = 0;

	G_LoadGameData();

	snprintf(cmd, sizeof cmd, "exec \"%s\" -immediate", configfile);
	COM_ImmedExecute(cmd);

	PR_ApplyProfile(cv_ttlprofilen.value, 0);

	CONS_Printf("arcade: off, the game is itself again\n");
	S_StartSound(NULL, sfx_s3k63);
}

// A coin, from its key. Its line in the log (2026-12-14): the coins were
// the one XP of the machine's that left none, so a level reached on the
// title -- 45 to 46 on cabinet A, 0 to 6 on the Steam Machine, before any
// race -- could not be read back to them.
static void K_ArcadeCoin(INT32 keynum)
{
	S_StartSound(NULL, sfx_itemup);

	if (arcade.freeplay)
	{
		CONS_Printf("arcade: a coin (%s), free play: nothing\n", G_KeynumToString(keynum));
		return;
	}

	if (++arcade.coins >= arcade.coinspercredit)
	{
		arcade.coins = 0;
		if (arcade.credits < ARCADE_MAXCREDITS)
			arcade.credits++;
	}

	CONS_Printf("arcade: a coin (%s): +%u XP, %u credit%s\n", G_KeynumToString(keynum),
		(unsigned)ARCADE_XP_COIN, (unsigned)arcade.credits, (arcade.credits == 1) ? "" : "s");
	K_ArcadeAddXP(ARCADE_XP_COIN); // a coin can reach a level too
}

static boolean K_ArcadeCanPay(void)
{
	return (arcade.freeplay || arcade.credits > 0);
}

// A player pays as they come in: one credit, none in free play.
static void K_ArcadePay(void)
{
	if (arcade.freeplay)
		return;

	arcade.credits--;
	K_ArcadeSaveDat();
}

boolean K_ArcadeCanJoin(void)
{
	return (!arcade.active || K_ArcadeCanPay());
}

boolean K_ArcadePayJoin(void)
{
	if (!arcade.active)
		return true;

	if (!K_ArcadeCanPay())
	{
		S_StartSound(NULL, sfx_s3kb2);
		return false;
	}

	K_ArcadePay();
	return true;
}

// From the title to the game's menus, the way M_StartControlPanel goes
// there, but to the arcade's screen and not the main menu.
static void K_ArcadeEnterMenus(menu_t *def)
{
	UINT8 i;

	G_ResetAllDeviceGameKeyDown();
	memset(menucmd, 0, sizeof menucmd);
	for (i = 0; i < MAXSPLITSCREENPLAYERS; i++)
		menucmd[i].delay = MENUDELAYTIME;

	if (titlemapinaction)
	{
		SV_StopServer();
		SV_ResetServer();
	}

	G_SetGamestate(GS_MENU);
	gameaction = ga_nothing;
	paused = false;
	CON_ToggleOff();
	modeattacking = ATTACKING_NONE;
	Music_Stop("title");

	restoreMenu = NULL;
	menuactive = true;

	// The menu the game was last on is not left through its quit routine:
	// the arcade's screen is the first.
	currentMenu = def;
	M_SetupNextMenu(def, true);
	M_UpdateMenuBGImage(true);
}

// A press on the title: its credit, then the game's character select. As
// in the game (G_Responder), a gamepad's press makes it P1's device; P1
// then joins on the character select by pressing, the game's own way
// (M_HandlePressStart), their credit already paid. The others join there.
static void K_ArcadeStartSession(INT32 device)
{
	if (!K_ArcadePayJoin())
		return;

	arcade.phase = ARCADE_FLOW;
	arcade.stage = STAGE_NONE;
	arcade.lanhost = arcade.lanjoining = false;
	arcade.lanask = 0;
	arcade.lannode = -1;
	arcade.lanlobby = arcade.netvote = arcade.netvotesent = false;
	K_ArcadeClearSession();

	if (device > 0)
		G_SetDeviceForPlayer(0, device);

	K_ArcadeEnterMenus(&PLAY_CharSelectDef);
}

//
// The LAN lobby's net command (Gibax, 2026-12-13): XD_ARCADE, three bytes --
// what, a mode's place in the lobby's list, whether it is a vote. The host
// opens the lobby's vote and says what won; each player says where their
// cursor is, and their vote. The game carries it in its tics, to every
// machine in the same order.
//

typedef enum
{
	ARCADENET_OPENVOTE, // the host: the lobby votes on the mode
	ARCADENET_VOTE,     // a player: their cursor, and whether they voted
	ARCADENET_RESULT,   // the host: the mode that won
	NUMARCADENET
} arcadenet_t;

static void K_ArcadeSendNet(UINT8 local, arcadenet_t what, UINT8 mode, boolean voted)
{
	UINT8 buf[3], *p = buf;

	WRITEUINT8(p, (UINT8)what);
	WRITEUINT8(p, mode);
	WRITEUINT8(p, voted ? 1 : 0);
	SendNetXCmdForPlayer(local, XD_ARCADE, buf, p - buf);
}

// A cabinet that joined another's game on the LAN: the host's server picks
// what comes next (the next map is the server's, G_GetNextMap).
static boolean K_ArcadeFollowsHost(void)
{
	return (netgame && !server);
}

// The lobby's people: everyone, then those of the other cabinets.
static UINT8 K_ArcadeLobbyPeople(boolean others)
{
	UINT8 i, n = 0;

	for (i = 0; i < MAXPLAYERS; i++)
	{
		if (!playeringame[i] || players[i].bot)
			continue;
		if (others && P_IsMachineLocalPlayer(&players[i]))
			continue;
		n++;
	}

	return n;
}

static boolean K_ArcadeLobbyAllVoted(void)
{
	UINT8 i;

	for (i = 0; i < MAXPLAYERS; i++)
	{
		if (playeringame[i] && !players[i].bot && !arcade.netvoted[i])
			return false;
	}

	return true;
}

//
// The vote on the mode (spec, 2)
//

static boolean K_ArcadeModeInput(INT32 ch);
static void K_ArcadeDrawModeVote(void);
static void K_ArcadeOpenGpLevel(void);

// The modes, as the game's own menus start them (play-local-1.c,
// play-local-race-1.c): M_LevelSelectInit reads mvar1 (0 match, 1 time
// attack, 2 grand prix) and mvar2 (the gametype).
static const menuitem_t arcade_gp =
	{IT_STRING | IT_CALL, "Grand Prix", "Five races against the CPUs: finish on top!",
		"MENUI004", {.routine = M_LevelSelectInit}, 2, GT_RACE};
static const menuitem_t arcade_match =
	{IT_STRING | IT_CALL, "Match Race", "A single race, everyone for themselves!",
		"MENUI005", {.routine = M_LevelSelectInit}, 0, GT_RACE};
static const menuitem_t arcade_timetrial =
	{IT_STRING | IT_CALL, "Time Trial", "Race against the clock, alone!",
		"MENUI006", {.routine = M_LevelSelectInit}, 1, GT_RACE};
static const menuitem_t arcade_battle =
	{IT_STRING | IT_CALL, "Battle", "Last kart standing!",
		"MENUI011", {.routine = M_LevelSelectInit}, 0, GT_BATTLE};

// The game's drawer (M_DrawKartGamemodeMenu) keeps the last item for Back,
// alone at the bottom right; the arcade has no Back, so an empty item
// closes the list and the modes follow one another (the first test drew
// Match Race down there, away from Time Trial).
static const menuitem_t arcade_modeend =
	{IT_SPACE, NULL, NULL, NULL, {NULL}, 0, 0};

static menuitem_t ARCADE_ModeMenu[ARCADE_MAXMODES + 1];
static UINT8 arcade_nummodes;

static menu_t ARCADE_ModeDef = {
	0, // set when it opens
	NULL,
	0,
	ARCADE_ModeMenu,
	0, 0,
	0, 0,
	MBF_CANTRESTORE,
	NULL,
	1, 5,
	K_ArcadeDrawModeVote,
	NULL,
	NULL,
	NULL,
	NULL,
	K_ArcadeModeInput
};

// The modes to vote on. Alone: Grand Prix, Time Trial, Match Race.
// Together: Grand Prix, Match Race, Battle. A LAN lobby of several cabinets:
// Match Race, Battle -- the game plays no Grand Prix over a network (its
// cup start restarts the server, M_StartCup: "future Online GP"), and Time
// Trial is one player's. The lobby's list is the same on every cabinet:
// a vote travels as its place in it.
static void K_ArcadeBuildModes(boolean lobby)
{
	UINT8 n = 0;

	if (lobby)
	{
		ARCADE_ModeMenu[n++] = arcade_match;
		ARCADE_ModeMenu[n++] = arcade_battle;
	}
	else
	{
		ARCADE_ModeMenu[n++] = arcade_gp;
		if (setup_numplayers <= 1)
		{
			ARCADE_ModeMenu[n++] = arcade_timetrial;
			ARCADE_ModeMenu[n++] = arcade_match;
		}
		else
		{
			ARCADE_ModeMenu[n++] = arcade_match;
			ARCADE_ModeMenu[n++] = arcade_battle;
		}
	}

	arcade_nummodes = n;
	ARCADE_ModeMenu[n++] = arcade_modeend;

	ARCADE_ModeDef.numitems = n;
	ARCADE_ModeDef.lastOn = 0;
	memset(arcade.modepos, 0, sizeof arcade.modepos);
	memset(arcade.modevoted, 0, sizeof arcade.modevoted);
}

static void K_ArcadeOpenModeVote(void)
{
	K_ArcadeBuildModes(false);
	M_SetupNextMenu(&ARCADE_ModeDef, false);
}

// The rules every mode plays by (spec, 3): Gear 2, no Encore.
static void K_ArcadeSetRules(void)
{
	CV_StealthSetValue(&cv_dummygpdifficulty, KARTSPEED_NORMAL);
	CV_StealthSetValue(&cv_dummykartspeed, KARTSPEED_NORMAL);
	CV_StealthSetValue(&cv_dummygpencore, 0);
}

// A Match Race starts on the game's own map vote (Gibax, 2026-12-10; spec 3:
// three courses and a random one), as each of its rounds goes on to it. The
// level select would start it on a map (M_LevelSelected); here, its server
// and its players start with no map, then the vote.
static void K_ArcadeStartMapVote(INT16 gt)
{
	// The level select's own settings for a Match Race (M_LevelSelectInit),
	// Encore off for good (spec 3).
	CV_StealthSet(&cv_kartbot, cv_dummymatchbots.string);
	CV_StealthSet(&cv_kartencore, "Off");
	CV_StealthSet(&cv_kartspeed, cv_dummykartspeed.string);

	// The LAN's host: its game is open to the other cabinets, as Host Game's.
	levellist.newgametype = gt;
	levellist.netgame = arcade.lanhost;

	// As M_LevelSelected: the wipe, and this machine's server stopped, set
	// for the gametype (gamestate GS_NULL from here, so that closing the
	// menus does not start the title).
	multiplayer = true;
	M_MenuToLevelPreamble((UINT8)max(0, cv_splitplayers.value - 1), false);
	restoreMenu = NULL; // after the game, the title
	M_ClearMenus(true);

	// The server and the vote, out of the menus' ticker: from the console's
	// buffer, where the game itself finishes a map change (TryRunTics) and
	// joins a game (connect). Starting a server waits on its own connection,
	// which takes the menus' lock.
	arcade.votegametype = gt;
	arcade.votepending = true;
	COM_BufAddText("arcademapvote\n");
}

// "arcademapvote": the arcade's own, and only when it is due.
static void K_ArcadeMapVote_f(void)
{
	if (!arcade.active || !arcade.votepending)
		return;

	arcade.votepending = false;

	// This machine's server and its players, as the first map change of a
	// game starts them (D_MapChange). The players are added on the first
	// tic, before the vote that follows them.
	K_ArcadeStockNetcode();
	K_ArcadeShareTimer();
	SV_SpawnServer();

	if (!Playing() || !server)
	{
		CONS_Alert(CONS_ERROR, "arcade: the map vote's game did not start\n");
		K_ArcadeToTitle();
		D_StartTitle();
		return;
	}

	CONS_Printf("arcade: %s, the map vote\n", gametypes[arcade.votegametype]->name);
	D_SetupVote(arcade.votegametype);
}

// The mode with the most votes, a draw drawn at random. A player who has
// not voted when the time runs out votes where their cursor is.
static void K_ArcadeModeResolve(void)
{
	UINT8 votes[ARCADE_MAXMODES] = {0};
	UINT8 ties[ARCADE_MAXMODES];
	UINT8 best = 0, numties = 0, winner, i;
	const UINT8 n = arcade_nummodes;

	if (n == 0)
		return;

	for (i = 0; i < setup_numplayers && i < MAXSPLITSCREENPLAYERS; i++)
	{
		if (arcade.modepos[i] < n)
			votes[arcade.modepos[i]]++;
	}

	for (i = 0; i < n; i++)
	{
		if (votes[i] > best)
			best = votes[i];
	}

	for (i = 0; i < n; i++)
	{
		if (votes[i] == best)
			ties[numties++] = i;
	}

	winner = ties[(numties > 1) ? M_RandomKey(numties) : 0];

	K_ArcadeSetRules();
	itemOn = winner;

	// Match Race: the game's map vote, not its cup and course screens.
	if (ARCADE_ModeMenu[winner].mvar1 == 0 && ARCADE_ModeMenu[winner].mvar2 == GT_RACE)
	{
		CONS_Printf("arcade: Match Race won the vote\n");
		K_ArcadeStartMapVote(GT_RACE);
		return;
	}

	// Grand Prix: its level first (Gibax, 2026-12-13), then the game's cup
	// screen.
	if (ARCADE_ModeMenu[winner].mvar1 == 2)
	{
		arcade.gpwinner = winner;
		K_ArcadeOpenGpLevel();
		return;
	}

	ARCADE_ModeMenu[winner].itemaction.routine(0);

	// The LAN's host: Match Race and Battle are its netgame, as the game's
	// Host Game starts one (M_MPSetupNetgameMapSelect): the other cabinets
	// find it on the LAN and join. The level select's own init has just
	// set it back to an offline game.
	if (arcade.lanhost && ARCADE_ModeMenu[winner].mvar1 == 0)
		levellist.netgame = true;
}

static boolean K_ArcadeModeInput(INT32 ch)
{
	const UINT8 n = arcade_nummodes;
	boolean allvoted = true;
	UINT8 i;

	(void)ch;

	for (i = 0; i < setup_numplayers && i < MAXSPLITSCREENPLAYERS; i++)
	{
		if (arcade.modevoted[i])
			continue;

		allvoted = false;

		if (menucmd[i].delay > 0)
			continue;

		if (menucmd[i].dpad_ud != 0)
		{
			arcade.modepos[i] = (UINT8)((arcade.modepos[i] + n + ((menucmd[i].dpad_ud > 0) ? 1 : -1)) % n);
			S_StartSound(NULL, sfx_s3k5b);
			M_SetMenuDelay(i);
		}
		else if (M_MenuConfirmPressed(i))
		{
			arcade.modevoted[i] = true;
			S_StartSound(NULL, sfx_s3k63);
			M_SetMenuDelay(i);
		}
		else
			continue;

		// A LAN lobby: every cabinet hears where the cursor is, and the
		// vote (the host counts them).
		if (arcade.netvote)
			K_ArcadeSendNet(i, ARCADENET_VOTE, arcade.modepos[i], arcade.modevoted[i]);
	}

	// The game's drawer shows the first player's cursor.
	itemOn = arcade.modepos[0];

	// Everyone has voted: no more waiting, the ticker counts the votes. In a
	// LAN lobby, everyone on every cabinet, as the host hears them.
	if (arcade.netvote)
	{
		if (server && K_ArcadeLobbyAllVoted())
			arcade.stageleft = 0;
	}
	else if (allvoted)
		arcade.stageleft = 0;

	return true;
}

static void K_ArcadeDrawModeVote(void)
{
	const UINT8 n = arcade_nummodes;
	UINT8 i;

	M_DrawKartGamemodeMenu();

	// A LAN lobby: each mode's votes, every cabinet's.
	if (arcade.netvote)
	{
		UINT8 votes[ARCADE_MAXMODES] = {0}, voters = 0, done = 0;

		for (i = 0; i < MAXPLAYERS; i++)
		{
			if (!playeringame[i] || players[i].bot)
				continue;
			voters++;
			if (arcade.netvoted[i])
			{
				done++;
				if (arcade.netmode[i] < n)
					votes[arcade.netmode[i]]++;
			}
		}

		// Above this cabinet's own players' lines.
		V_DrawThinString(8, BASEVIDHEIGHT - 92, V_SNAPTOBOTTOM|V_SNAPTOLEFT|V_YELLOWMAP,
			va("LAN LOBBY: %u / %u VOTED", (unsigned)done, (unsigned)voters));
		for (i = 0; i < n; i++)
			V_DrawThinString(8, BASEVIDHEIGHT - 82 + i*10, V_SNAPTOBOTTOM|V_SNAPTOLEFT,
				va("%s  %u", ARCADE_ModeMenu[i].text, (unsigned)votes[i]));
	}

	if (setup_numplayers <= 1)
		return;

	// Who votes for what.
	for (i = 0; i < setup_numplayers && i < MAXSPLITSCREENPLAYERS; i++)
	{
		const UINT8 pos = (arcade.modepos[i] < n) ? arcade.modepos[i] : 0;

		V_DrawThinString(8, BASEVIDHEIGHT - 52 + i*10, V_SNAPTOBOTTOM|V_SNAPTOLEFT
			|(arcade.modevoted[i] ? V_GREENMAP : 0),
			va("P%u  %s%s", (unsigned)(i + 1), ARCADE_ModeMenu[pos].text,
				arcade.modevoted[i] ? "  OK" : ""));
	}
}

//
// A Grand Prix's level (Gibax, 2026-12-13): chosen once the Grand Prix has
// won the vote, before its cup. One cursor, which any player of the cabinet
// moves and confirms; the time up, the level under it.
//

static boolean K_ArcadeGpLevelInput(INT32 ch);
static void K_ArcadeDrawGpLevel(void);

static menuitem_t ARCADE_GpLevelMenu[] =
{
	{IT_SPACE, NULL, NULL, NULL, {NULL}, 0, 0},
};

static menu_t ARCADE_GpLevelDef = {
	sizeof (ARCADE_GpLevelMenu) / sizeof (menuitem_t),
	NULL,
	0,
	ARCADE_GpLevelMenu,
	0, 0,
	0, 0,
	MBF_CANTRESTORE,
	NULL,
	1, 5,
	K_ArcadeDrawGpLevel,
	NULL,
	NULL,
	NULL,
	NULL,
	K_ArcadeGpLevelInput
};

static void K_ArcadeOpenGpLevel(void)
{
	UINT8 i;

	// The presses that voted do not choose here.
	for (i = 0; i < MAXSPLITSCREENPLAYERS; i++)
		menucmd[i].delay = MENUDELAYTIME;

	ARCADE_GpLevelDef.lastOn = 0;
	M_SetupNextMenu(&ARCADE_GpLevelDef, false);
}

// The level chosen: the Grand Prix starts as the vote would have started it
// (M_LevelSelectInit reads the mode's item, under the vote's menu).
static void K_ArcadeGpLevelDone(void)
{
	const UINT8 lv = (arcade.gplevel < ARCADE_GPLEVELS) ? arcade.gplevel : 0;

	CONS_Printf("arcade: Grand Prix, %s (%s, %s)\n", arcade_gplevels[lv].name,
		arcade_gplevels[lv].bots, arcade_gplevels[lv].times);

	currentMenu = &ARCADE_ModeDef;
	itemOn = arcade.gpwinner;
	ARCADE_ModeMenu[arcade.gpwinner].itemaction.routine(0);
}

static boolean K_ArcadeGpLevelInput(INT32 ch)
{
	UINT8 i;

	(void)ch;

	for (i = 0; i < setup_numplayers && i < MAXSPLITSCREENPLAYERS; i++)
	{
		if (menucmd[i].delay > 0)
			continue;

		if (menucmd[i].dpad_ud != 0)
		{
			arcade.gplevel = (UINT8)((arcade.gplevel + ARCADE_GPLEVELS
				+ ((menucmd[i].dpad_ud > 0) ? 1 : -1)) % ARCADE_GPLEVELS);
			S_StartSound(NULL, sfx_s3k5b);
			M_SetMenuDelay(i);
		}
		else if (M_MenuConfirmPressed(i) || M_MenuButtonPressed(i, MBT_START))
		{
			S_StartSound(NULL, sfx_s3k63);
			M_SetMenuDelay(i);
			arcade.stageleft = 0; // the ticker starts the Grand Prix
			break;
		}
	}

	return true;
}

static void K_ArcadeDrawGpLevel(void)
{
	const INT32 boxw = 220, boxh = 112;
	const INT32 x = (BASEVIDWIDTH - boxw)/2, y = 44;
	UINT8 i;

	V_DrawFill(x, y, boxw, boxh, 159);
	V_DrawCenteredMenuString(BASEVIDWIDTH/2, y + 6, V_YELLOWMAP, "GRAND PRIX LEVEL");

	for (i = 0; i < ARCADE_GPLEVELS; i++)
	{
		const INT32 ly = y + 30 + i*16;
		const INT32 hl = (i == arcade.gplevel) ? V_YELLOWMAP : 0;

		if (i == arcade.gplevel)
			V_DrawThinString(x + 10, ly, hl, ">");
		V_DrawThinString(x + 20, ly, hl, arcade_gplevels[i].name);
		V_DrawThinString(x + 56, ly, hl, arcade_gplevels[i].bots);
		V_DrawRightAlignedThinString(x + boxw - 12, ly, hl, arcade_gplevels[i].times);
	}

	V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 12, V_GRAYMAP,
		"UP / DOWN: CHOOSE   A: GO   (SPEED: GEAR 2)");
}

//
// The LAN wait (spec, 2): after the characters, so that each cabinet knows
// how many players it brings -- the game takes 16 (MAXPLAYERS).
//

static boolean K_ArcadeLanInput(INT32 ch);
static void K_ArcadeDrawLanWait(void);
static boolean K_ArcadeBlinkOn(void);

static menuitem_t ARCADE_LanMenu[] =
{
	{IT_SPACE, NULL, NULL, NULL, {NULL}, 0, 0},
};

static menu_t ARCADE_LanDef = {
	sizeof (ARCADE_LanMenu) / sizeof (menuitem_t),
	NULL,
	0,
	ARCADE_LanMenu,
	0, 0,
	0, 0,
	MBF_CANTRESTORE,
	NULL,
	1, 5,
	K_ArcadeDrawLanWait,
	NULL,
	NULL,
	NULL,
	NULL,
	K_ArcadeLanInput
};

// The LAN search, the game's own (CL_UpdateServerList: a broadcast, as its
// server browser's LAN search), every two seconds until a game is found;
// this machine's own address is asked as well, for two cabinets on one PC.
// CL_UpdateServerList empties the game's list first.
static void K_ArcadeLanAsk(void)
{
	arcade.lanask = 2*TICRATE;

	CL_UpdateServerList();

	if (netgame && arcade.lannode < 0)
		arcade.lannode = I_NetMakeNode("127.0.0.1");

	if (arcade.lannode > 0)
		CL_AskServerInfo(arcade.lannode);
}

// An arcade screen opened over a netgame's own state (the lobby's wait,
// not the menus' GS_MENU), as the continue question opens over the
// intermission.
static void K_ArcadeOpenNetMenu(menu_t *def)
{
	UINT8 i;

	G_ResetAllDeviceGameKeyDown();
	memset(menucmd, 0, sizeof menucmd);
	for (i = 0; i < MAXSPLITSCREENPLAYERS; i++)
		menucmd[i].delay = MENUDELAYTIME;

	if (menumessage.active)
		M_StopMessage(0);

	restoreMenu = NULL;
	menuactive = true;
	currentMenu = def;
	def->lastOn = 0;
	M_SetupNextMenu(def, true);
}

// Nobody found on the LAN: this cabinet opens its lobby, a netgame of its
// own with no map yet, and stays on the LAN screen while the others join it
// (Gibax, 2026-12-13: "the lobby starts from this screen"). The server
// starts as the map vote's does (K_ArcadeStartMapVote), from the console's
// buffer; with no map, the game keeps its players, and those who join, in
// its wait for a map (GS_WAITINGPLAYERS: a joining client loads the last
// map the server loaded, the title's, and waits). Its rollback does
// nothing outside a level.
static void K_ArcadeLanOpenLobby(void)
{
	if (netgame && !Playing())
		D_CloseConnection(); // the search's; the server opens its own

	arcade.lannode = -1;
	arcade.lanhost = true;
	arcade.lanlobby = true;
	arcade.netvote = arcade.netvotesent = false;

	levellist.newgametype = GT_RACE;
	levellist.netgame = true;
	multiplayer = true;
	M_MenuToLevelPreamble((UINT8)max(0, cv_splitplayers.value - 1), true);

	COM_BufAddText("arcadelobby\n");
}

// The lobby's host alone when its wait is over: its server closes as the
// game leaves a netgame (exitgame: D_QuitNetGame, CL_Reset), and the
// cabinet votes on its own, as before the lobby. Its Match Race and Battle
// are still open to the LAN (lanhost).
static void K_ArcadeLanCloseLobby(void)
{
	INT32 i;

	arcade.lanlobby = arcade.netvote = arcade.netvotesent = false;

	D_QuitNetGame();
	CL_Reset();
	for (i = 0; i < MAXPLAYERS; i++)
		CL_ClearPlayer(i);

	G_SetGamestate(GS_MENU);
}

// "arcadelobby": the arcade's own, and only when it is due.
static void K_ArcadeLobby_f(void)
{
	if (!arcade.active || !arcade.lanlobby || !arcade.lanhost || serverrunning)
		return;

	K_ArcadeStockNetcode();
	K_ArcadeShareTimer();
	SV_SpawnServer();

	if (!Playing() || !server || !netgame)
	{
		CONS_Alert(CONS_ERROR, "arcade: LAN: the lobby did not open\n");
		K_ArcadeLanCloseLobby();
		K_ArcadeOpenNetMenu(&ARCADE_LanDef);
		K_ArcadeOpenModeVote();
		return;
	}

	CONS_Printf("arcade: LAN: the lobby is open, the other cabinets can join\n");

	if (!menuactive || currentMenu != &ARCADE_LanDef)
		K_ArcadeOpenNetMenu(&ARCADE_LanDef);
}

// A game found on the LAN: this cabinet's players join it now, as the
// game's server browser joins one (connect node), and wait in its lobby.
// "arcadejoined" follows the join: connecting waits until it is done.
static void K_ArcadeLanJoin(void)
{
	arcade.lanjoining = true;
	CONS_Printf("arcade: LAN: joining %s\n", serverlist[0].info.servername);
	arcade.stage = STAGE_NONE;
	COM_BufAddText(va("connect node %d\narcadejoined\n", (int)serverlist[0].node));
	M_PleaseWait();
}

static void K_ArcadeJoined_f(void)
{
	if (!arcade.active || !arcade.lanjoining)
		return;

	arcade.lanjoining = false;

	// Refused or lost: the game's own message, then the title.
	if (!netgame || server || !Playing())
	{
		CONS_Printf("arcade: LAN: the join did not go through\n");
		return;
	}

	arcade.lanlobby = true;
	arcade.netvote = arcade.netvotesent = false;
	CONS_Printf("arcade: LAN: in the host's lobby, its vote to come\n");
	K_ArcadeOpenNetMenu(&ARCADE_LanDef);
}

static void K_ArcadeLanSearch(void)
{
	// In a lobby, or joining one: no more search (a new one would clear the
	// list, and close the node of the game being joined: SL_ClearServerList).
	if (arcade.lanlobby || arcade.lanjoining)
		return;

	// Found: join.
	if (serverlistcount > 0)
	{
		K_ArcadeLanJoin();
		return;
	}

	// Nobody, a few seconds on: this cabinet's lobby.
	if (arcade.lansearch > 0)
		arcade.lansearch--;
	else
	{
		K_ArcadeLanOpenLobby();
		return;
	}

	if (arcade.lanask > 0)
	{
		arcade.lanask--;
		return;
	}

	K_ArcadeLanAsk();
}

// The wait is over (its time, or Start). The lobby's host: the lobby votes
// on the mode if another cabinet joined (its ask, once), else it closes
// and this cabinet votes alone. A cabinet in a host's lobby waits for the
// host. Before any lobby (Start in the first seconds): a game found is
// joined, or this cabinet goes on alone, as before the lobby.
static void K_ArcadeLanDecide(void)
{
	if (arcade.lanjoining)
		return;

	if (arcade.lanlobby)
	{
		if (K_ArcadeFollowsHost() || arcade.netvotesent)
			return;

		if (K_ArcadeLobbyPeople(true) > 0)
		{
			CONS_Printf("arcade: LAN: %u player%s in the lobby, its vote\n",
				(unsigned)K_ArcadeLobbyPeople(false), (K_ArcadeLobbyPeople(false) == 1) ? "" : "s");
			arcade.netvotesent = true;
			K_ArcadeSendNet(0, ARCADENET_OPENVOTE, 0, false);
			return;
		}

		CONS_Printf("arcade: LAN: nobody joined, the lobby closes\n");
		K_ArcadeLanCloseLobby();
		K_ArcadeOpenModeVote();
		return;
	}

	if (serverlistcount > 0)
	{
		K_ArcadeLanJoin();
		return;
	}

	if (netgame && !Playing())
		D_CloseConnection();

	arcade.lannode = -1;
	arcade.lanhost = true;
	CONS_Printf("arcade: LAN: nobody found, this cabinet hosts\n");
	K_ArcadeOpenModeVote();
}

// Start, or a confirm, from a player at this cabinet: no more waiting. Not
// in the screen's first second, so that the presses that ended the
// characters do not skip it; not in a host's lobby, where the host starts.
static void K_ArcadeLanGo(void)
{
	if (arcade.stage != STAGE_LAN || ARCADE_LANTIME - arcade.stageleft < TICRATE
		|| (arcade.lanlobby && K_ArcadeFollowsHost()))
		return;

	arcade.stageleft = 0;
}

static boolean K_ArcadeLanInput(INT32 ch)
{
	UINT8 i;

	(void)ch;

	for (i = 0; i < setup_numplayers && i < MAXSPLITSCREENPLAYERS; i++)
	{
		if (menucmd[i].delay > 0)
			continue;

		if (M_MenuConfirmPressed(i) || M_MenuButtonPressed(i, MBT_START))
		{
			M_SetMenuDelay(i);
			K_ArcadeLanGo();
		}
	}

	return true;
}

// A player's face, in the color they chose (the character's own if they
// kept Default, as the character select shows it), fitted to a square of
// side `size` centered on (cx, cy). The face's size is read from its patch,
// not assumed: a small one is scaled up by a whole number, a big one down.
static void K_ArcadeDrawFace(INT32 cx, INT32 cy, INT32 size, UINT8 p)
{
	const INT16 sk = setup_player[p].skin;
	UINT16 color = setup_player[p].color;
	patch_t *face;
	INT32 w, h, big;
	fixed_t scale;

	if (sk < 0 || sk >= numskins)
		return;

	face = faceprefix[sk][FACE_WANTED];
	if (face == NULL)
		return;

	if (color == SKINCOLOR_NONE)
		color = skins[sk]->prefcolor;

	w = SHORT(face->width);
	h = SHORT(face->height);
	big = max(w, h);
	if (big <= 0)
		return;

	if (big <= size)
		scale = (size / big) * FRACUNIT;
	else
		scale = FixedDiv(size * FRACUNIT, big * FRACUNIT);

	V_DrawFixedPatch(
		cx*FRACUNIT - (w * scale)/2 + SHORT(face->leftoffset) * scale,
		cy*FRACUNIT - (h * scale)/2 + SHORT(face->topoffset) * scale,
		scale, 0, face,
		R_GetTranslationColormap(sk, (skincolornum_t)color, GTC_MENUCACHE));
}

static void K_ArcadeDrawLanWait(void)
{
	const INT32 boxw = 220, boxh = 130;
	const INT32 x = (BASEVIDWIDTH - boxw)/2, y = 34;
	const INT32 cellw = boxw / MAXSPLITSCREENPLAYERS;
	const UINT8 n = min(setup_numplayers, MAXSPLITSCREENPLAYERS);
	const INT32 left = BASEVIDWIDTH/2 - (n * cellw)/2;
	UINT8 i;

	V_DrawFill(x, y, boxw, boxh, 159);
	V_DrawCenteredMenuString(BASEVIDWIDTH/2, y + 6, 0, "LINKING CABINETS");

	V_DrawCenteredThinString(BASEVIDWIDTH/2, y + 22, 0,
		va("THIS CABINET: %u PLAYER%s", (unsigned)setup_numplayers,
			(setup_numplayers == 1) ? "" : "S"));

	// The cabinet's players side by side: P1, their face in their color,
	// their character's name.
	for (i = 0; i < n; i++)
	{
		const INT16 sk = setup_player[i].skin;
		const INT32 cx = left + i*cellw + cellw/2;

		V_DrawCenteredThinString(cx, y + 34, V_YELLOWMAP, va("P%u", (unsigned)(i + 1)));
		K_ArcadeDrawFace(cx, y + 60, 32, i);
		V_DrawCenteredThinString(cx, y + 80, V_GRAYMAP,
			(sk >= 0 && sk < numskins) ? skins[sk]->realname : "?");
	}

	// The LAN: the lobby, the game found, or the search.
	if (arcade.lanlobby && K_ArcadeFollowsHost())
	{
		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 32, V_GREENMAP,
			va("IN THE LOBBY: %u PLAYERS", (unsigned)K_ArcadeLobbyPeople(false)));
		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 22, V_GRAYMAP,
			"THE HOST STARTS THE VOTE");
		return;
	}
	else if (arcade.lanlobby)
	{
		const UINT8 others = K_ArcadeLobbyPeople(true);

		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 32, others ? V_GREENMAP : V_GRAYMAP,
			others ? va("LOBBY OPEN: %u PLAYER%s JOINED", (unsigned)others, (others == 1) ? "" : "S")
				: "LOBBY OPEN: WAITING FOR CABINETS");
		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 22, V_GRAYMAP,
			va("%u S LEFT", (unsigned)(arcade.stageleft / TICRATE)));
		if (K_ArcadeBlinkOn())
			V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 12, V_YELLOWMAP,
				others ? "PRESS START TO VOTE" : "PRESS START TO GO");
		return;
	}
	else if (serverlistcount > 0)
	{
		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 32, V_GREENMAP,
			va("CABINET FOUND: %.20s", serverlist[0].info.servername));
		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 22, V_GRAYMAP,
			va("ITS GAME: %u / %u PLAYERS", (unsigned)serverlist[0].info.numberofplayer,
				(unsigned)serverlist[0].info.maxplayer));
	}
	else
	{
		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 32, V_GRAYMAP, "SEARCHING THE LAN...");
		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 22, V_GRAYMAP,
			"NOBODY YET: THIS CABINET WILL OPEN A LOBBY");
	}

	if (K_ArcadeBlinkOn())
		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 12, V_YELLOWMAP,
			(serverlistcount > 0) ? "JOINING ITS LOBBY..." : "PRESS START TO GO ALONE");
}

static void K_ArcadeOpenLanWait(void)
{
	ARCADE_LanDef.lastOn = 0;
	M_SetupNextMenu(&ARCADE_LanDef, false);
}

//
// The LAN lobby's vote on the mode (Gibax, 2026-12-13): every cabinet's
// players vote on one screen, the host counts.
//

static void K_ArcadeOpenLobbyVote(void)
{
	if (arcade.netvote)
		return;

	arcade.netvote = true;
	memset(arcade.netmode, 0, sizeof arcade.netmode);
	memset(arcade.netvoted, 0, sizeof arcade.netvoted);

	K_ArcadeBuildModes(true);
	CONS_Printf("arcade: LAN: the lobby votes on the mode\n");
	K_ArcadeOpenNetMenu(&ARCADE_ModeDef);
}

// A Match Race won the lobby's vote: the game's map vote, for every
// cabinet at once (XD_SETUPVOTE sets everyone's vote, from their wait).
// The server is the lobby's, already running.
static void K_ArcadeLobbyMapVote(INT16 gt)
{
	CV_StealthSet(&cv_kartbot, cv_dummymatchbots.string);
	CV_StealthSet(&cv_kartencore, "Off");
	CV_StealthSet(&cv_kartspeed, cv_dummykartspeed.string);

	restoreMenu = NULL;
	M_ClearMenusNoTitle(false);

	arcade.votegametype = gt;
	CONS_Printf("arcade: %s, the map vote (the LAN lobby)\n", gametypes[gt]->name);
	D_SetupVote(gt);
}

// The host counts: every player's vote, or where their cursor is; a draw
// drawn at random. Every cabinet hears what won; the host starts it.
static void K_ArcadeLobbyResolve(void)
{
	UINT8 votes[ARCADE_MAXMODES] = {0};
	UINT8 ties[ARCADE_MAXMODES];
	UINT8 best = 0, numties = 0, winner, i;
	const UINT8 n = arcade_nummodes;

	if (!arcade.netvote || !server || n == 0)
		return;

	for (i = 0; i < MAXPLAYERS; i++)
	{
		if (playeringame[i] && !players[i].bot && arcade.netmode[i] < n)
			votes[arcade.netmode[i]]++;
	}

	for (i = 0; i < n; i++)
	{
		if (votes[i] > best)
			best = votes[i];
	}

	for (i = 0; i < n; i++)
	{
		if (votes[i] == best)
			ties[numties++] = i;
	}

	winner = ties[(numties > 1) ? M_RandomKey(numties) : 0];

	arcade.netvote = false;
	arcade.lanlobby = false;
	K_ArcadeSendNet(0, ARCADENET_RESULT, winner, false);
	CONS_Printf("arcade: LAN: the lobby's vote: %s\n", ARCADE_ModeMenu[winner].text);

	K_ArcadeSetRules();
	itemOn = winner;

	if (ARCADE_ModeMenu[winner].mvar2 == GT_RACE)
	{
		K_ArcadeLobbyMapVote(GT_RACE);
		return;
	}

	// Battle: the game's cup and course screens, on the host (Gibax kept
	// them for Battle); in a netgame, the course chosen loads for every
	// cabinet (M_LevelSelected: D_MapChange, no server restart outside
	// GS_MENU).
	ARCADE_ModeMenu[winner].itemaction.routine(0);
	levellist.netgame = true;
}

// XD_ARCADE, on every machine.
static void Got_ArcadeCmd(const UINT8 **cp, INT32 playernum)
{
	const UINT8 what = READUINT8(*cp);
	const UINT8 mode = READUINT8(*cp);
	const UINT8 voted = READUINT8(*cp);

	if (!arcade.active || !arcade.lanlobby || playernum < 0 || playernum >= MAXPLAYERS)
		return;

	switch ((arcadenet_t)what)
	{
		case ARCADENET_OPENVOTE:
			if (playernum != serverplayer)
			{
				CONS_Alert(CONS_WARNING, "arcade: LAN: a lobby vote opened by %s, not the host\n", player_names[playernum]);
				return;
			}
			K_ArcadeOpenLobbyVote();
			break;

		case ARCADENET_VOTE:
			if (!arcade.netvote || mode >= arcade_nummodes)
				return;
			arcade.netmode[playernum] = mode;
			if (voted)
				arcade.netvoted[playernum] = true;
			break;

		case ARCADENET_RESULT:
			if (playernum != serverplayer)
			{
				CONS_Alert(CONS_WARNING, "arcade: LAN: a lobby result from %s, not the host\n", player_names[playernum]);
				return;
			}
			if (server)
				return; // the host started it as it counted
			arcade.netvote = false;
			arcade.lanlobby = false;
			CONS_Printf("arcade: LAN: the lobby's vote: %s; the host starts it\n",
				(mode < arcade_nummodes) ? ARCADE_ModeMenu[mode].text : "?");
			if (menuactive)
				M_ClearMenusNoTitle(false);
			arcade.stage = STAGE_NONE;
			break;

		default:
			break;
	}
}

//
// The controls (Gibax, 2026-12-13): each player picks how their gamepad
// drives, one of four layouts. The keyboard keeps its own keys. The game's
// own layout (g_input.c) is the first. Since 2026-12-14 the choice is the
// character select's first step, in place of the profiles (Gibax: "sur
// l'écran de selection des persos, comme les profils, en fait tu le fais à
// la place des profils de base, avec maybe un ptit schéma"): the player's
// card shows the game's Saturn pad (the input display's), each button the
// layout uses colored as its control (Gibax, 2026-12-14, between it and a
// modern gamepad: "je préfère le controlleur saturn si c'est ok, comme ça
// on monte tout"). controls_pad = modern shows a modern gamepad made of the
// game's own button glyphs instead. The layouts are applied when the
// characters are done; until then the menus keep the game's.
//

#define ARCADE_PAD_A (KEY_JOY1+0)
#define ARCADE_PAD_B (KEY_JOY1+1)
#define ARCADE_PAD_Y (KEY_JOY1+3)
#define ARCADE_PAD_LB (KEY_JOY1+9)
#define ARCADE_PAD_RB (KEY_JOY1+10)
#define ARCADE_PAD_LT (KEY_AXIS1+8)
#define ARCADE_PAD_RT (KEY_AXIS1+9)

typedef enum
{
	LAYOUT_STANDARD, // the game's: A gas, X brake, LT item, RT drift
	LAYOUT_STANDARD2, // A gas, X brake, LB item, RB drift (Gibax, 2026-12-13)
	LAYOUT_TRIGGERS, // RT gas, X brake, A item, LT drift
	LAYOUT_BUMPERS,  // A gas, X brake, B item, LB or RB drift
	NUMLAYOUTS
} arcadelayout_t;

static const char *const arcade_layoutnames[NUMLAYOUTS] = {
	"STANDARD", "STANDARD 2", "TRIGGERS", "BUMPERS",
};

// The gamepad's buttons the layouts use, and what each one does.
typedef enum
{
	PADBTN_A, PADBTN_B, PADBTN_X, PADBTN_Y,
	PADBTN_LB, PADBTN_RB, PADBTN_LT, PADBTN_RT,
	NUMPADBTNS
} arcadepadbtn_t;

typedef enum
{
	PADACT_NONE, PADACT_GAS, PADACT_BRAKE, PADACT_ITEM, PADACT_DRIFT,
	NUMPADACTS
} arcadepadact_t;

static const UINT8 arcade_layoutacts[NUMLAYOUTS][NUMPADBTNS] = {
	//  A             B             X              Y            LB            RB            LT            RT
	{PADACT_GAS,  PADACT_NONE, PADACT_BRAKE, PADACT_NONE, PADACT_NONE,  PADACT_NONE,  PADACT_ITEM,  PADACT_DRIFT}, // STANDARD
	{PADACT_GAS,  PADACT_NONE, PADACT_BRAKE, PADACT_NONE, PADACT_ITEM,  PADACT_DRIFT, PADACT_NONE,  PADACT_NONE},  // STANDARD 2
	{PADACT_ITEM, PADACT_NONE, PADACT_BRAKE, PADACT_NONE, PADACT_NONE,  PADACT_NONE,  PADACT_DRIFT, PADACT_GAS},   // TRIGGERS
	{PADACT_GAS,  PADACT_ITEM, PADACT_BRAKE, PADACT_NONE, PADACT_DRIFT, PADACT_DRIFT, PADACT_NONE,  PADACT_NONE},  // BUMPERS
};

// Each control's color on the gamepad, and its word's under it.
static const UINT16 arcade_padactcolor[NUMPADACTS] = {
	SKINCOLOR_GREY, SKINCOLOR_GREEN, SKINCOLOR_RED, SKINCOLOR_BANANA, SKINCOLOR_BLUE,
};

// A layout's controls: the game's defaults, the gamepad's buttons (their
// second column, g_input.c) moved. A button a layout takes from another
// control gives that control a free one.
static void K_ArcadeLayoutControls(UINT8 layout, INT32 (*c)[MAXINPUTMAPPING])
{
	memcpy(c, gamecontroldefault, sizeof gamecontroldefault);

	switch ((arcadelayout_t)layout)
	{
		case LAYOUT_STANDARD2:
			// The game's, its triggers and shoulder buttons swapped.
			c[gc_item][1] = ARCADE_PAD_LB;
			c[gc_drift][1] = ARCADE_PAD_RB;
			c[gc_bail][1] = ARCADE_PAD_LT;  // LB is the item's
			c[gc_vote][1] = ARCADE_PAD_RT;  // RB is the drift's
			break;

		case LAYOUT_TRIGGERS:
			c[gc_accel][1] = ARCADE_PAD_RT;
			c[gc_drift][1] = ARCADE_PAD_LT;
			c[gc_item][1] = ARCADE_PAD_A;
			break;

		case LAYOUT_BUMPERS:
			c[gc_item][1] = ARCADE_PAD_B;
			c[gc_drift][1] = ARCADE_PAD_RB;
			c[gc_drift][2] = ARCADE_PAD_LB;
			c[gc_lookback][1] = ARCADE_PAD_LT; // B is the item's
			c[gc_bail][1] = ARCADE_PAD_Y;      // LB is the drift's
			c[gc_spindash][1] = ARCADE_PAD_RT; // Y is the bail's
			c[gc_vote][1] = 0;                 // RB is the drift's
			break;

		case LAYOUT_STANDARD:
		default:
			break;
	}
}

static UINT8 K_ArcadeLayoutOf(UINT8 num)
{
	return (num < MAXSPLITSCREENPLAYERS && arcade.layoutpos[num] < NUMLAYOUTS) ? arcade.layoutpos[num] : 0;
}

void K_ArcadeLayoutSeat(UINT8 num)
{
	if (num < MAXSPLITSCREENPLAYERS)
		arcade.layoutpos[num] = LAYOUT_STANDARD;
}

void K_ArcadeLayoutMove(UINT8 num, INT32 d)
{
	if (num < MAXSPLITSCREENPLAYERS && d != 0)
		arcade.layoutpos[num] = (UINT8)((K_ArcadeLayoutOf(num) + NUMLAYOUTS + ((d > 0) ? 1 : -1)) % NUMLAYOUTS);
}

// The characters are done (or their time is up: a player still on this
// step keeps the layout under their cursor): each layout is applied.
// Nothing applies a profile's controls again during the session: a
// connection does only with no profile at all (cv_currprofile -1,
// CL_ConnectToServer), and the arcade's players are Guest.
static void K_ArcadeApplyLayouts(void)
{
	INT32 controls[num_gamecontrols][MAXINPUTMAPPING];
	UINT8 i;

	for (i = 0; i < setup_numplayers && i < MAXSPLITSCREENPLAYERS; i++)
	{
		const UINT8 layout = K_ArcadeLayoutOf(i);

		K_ArcadeLayoutControls(layout, controls);
		G_ApplyControlScheme(i, controls);
		CONS_Printf("arcade: P%u drives with the %s layout\n", (unsigned)(i + 1), arcade_layoutnames[layout]);
	}
}

static UINT8 *K_ArcadePadColormap(arcadepadact_t act)
{
	return R_GetTranslationColormap(TC_RAINBOW, arcade_padactcolor[act], GTC_CACHE);
}

// One button glyph of the game's tooltips (graphics/Menus/Tooltip Buttons/
// Controllers/Generic, 16 by 18), in a control's color.
static void K_ArcadeDrawGlyph(INT32 x, INT32 y, const char *name, arcadepadact_t act)
{
	V_DrawMappedPatch(x, y, 0, W_CachePatchName(name, PU_CACHE), K_ArcadePadColormap(act));
}

// The face buttons: each glyph is the same diamond of four, its own button
// lit. Each circle sits at the same place in all four (A at the bottom, B
// on the right, X on the left, Y at the top), so a diamond with several
// buttons lit, each in its control's color, is drawn circle by circle.
static void K_ArcadeDrawPadFace(INT32 x, INT32 y, const UINT8 acts[NUMPADBTNS])
{
	static const struct { arcadepadbtn_t btn; const char *glyph; UINT8 rx, ry, rw, rh; } circles[4] = {
		{PADBTN_A, "TLG_A", 5, 10, 6, 8},
		{PADBTN_B, "TLG_B", 10, 5, 6, 6},
		{PADBTN_X, "TLG_X", 0, 5, 6, 6},
		{PADBTN_Y, "TLG_Y", 5, 0, 6, 6},
	};
	UINT8 i;

	// None lit: Y's diamond, its Y from A's.
	V_DrawScaledPatch(x, y, 0, W_CachePatchName("TLG_Y", PU_CACHE));
	V_SetClipRect((x + 5) << FRACBITS, y << FRACBITS, 6 << FRACBITS, 6 << FRACBITS, 0);
	V_DrawScaledPatch(x, y, 0, W_CachePatchName("TLG_A", PU_CACHE));
	V_ClearClipRect();

	for (i = 0; i < 4; i++)
	{
		const arcadepadact_t act = (arcadepadact_t)acts[circles[i].btn];

		if (act == PADACT_NONE)
			continue;

		V_SetClipRect((x + circles[i].rx) << FRACBITS, (y + circles[i].ry) << FRACBITS,
			circles[i].rw << FRACBITS, circles[i].rh << FRACBITS, 0);
		K_ArcadeDrawGlyph(x, y, circles[i].glyph, act);
		V_ClearClipRect();
	}
}

// A modern gamepad: the triggers and shoulder buttons above, the stick and
// the d-pad (steering, gray) on the left, the face buttons on the right.
static void K_ArcadeDrawModernPad(INT32 x, INT32 y, const UINT8 acts[NUMPADBTNS])
{
	K_ArcadeDrawGlyph(x, y, "TLG_L2", (arcadepadact_t)acts[PADBTN_LT]);
	K_ArcadeDrawGlyph(x + 14, y, "TLG_L1", (arcadepadact_t)acts[PADBTN_LB]);
	K_ArcadeDrawGlyph(x + 34, y, "TLG_R1", (arcadepadact_t)acts[PADBTN_RB]);
	K_ArcadeDrawGlyph(x + 48, y, "TLG_R2", (arcadepadact_t)acts[PADBTN_RT]);
	K_ArcadeDrawGlyph(x + 2, y + 14, "TLG_L3", PADACT_NONE);
	K_ArcadeDrawGlyph(x + 18, y + 20, "TLG_DP", PADACT_NONE);
	K_ArcadeDrawPadFace(x + 44, y + 16, acts);
}

// The game's Saturn pad (the input display's, PR2, 62 by 46), half as big
// again: its buttons are a few pixels, L and R a thin arc. Each of the
// gamepad's buttons is where the game's own defaults put it (g_input.c: A
// is A, B is B, X is X, Y is C, LB is Y, RB is Z, LT is L, RT is R), lit in
// its control's color; the others, the d-pad and START gray. Never the
// pressed buttons: L and R would be thinner still (seen 2026-12-14,
// captures 0090-0093).
#define ARCADE_SATURNSCALE (3*FRACUNIT/2)

static void K_ArcadeDrawSaturnPad(INT32 x, INT32 y, const UINT8 acts[NUMPADBTNS])
{
	static const char letters[NUMPADBTNS] = {'A', 'B', 'X', 'C', 'Y', 'Z', 'L', 'R'};
	const fixed_t fx = x << FRACBITS, fy = y << FRACBITS;
	UINT8 *const gray = K_ArcadePadColormap(PADACT_NONE);
	UINT8 i;

	V_DrawFixedPatch(fx, fy, ARCADE_SATURNSCALE, 0, W_CachePatchName("PR2CONT", PU_CACHE), NULL);
	V_DrawFixedPatch(fx, fy, ARCADE_SATURNSCALE, 0, W_CachePatchName("PR2PADN", PU_CACHE), gray);
	V_DrawFixedPatch(fx, fy, ARCADE_SATURNSCALE, 0, W_CachePatchName("PR2BTS", PU_CACHE), gray);

	for (i = 0; i < NUMPADBTNS; i++)
	{
		V_DrawFixedPatch(fx, fy, ARCADE_SATURNSCALE, 0,
			W_CachePatchName(va("PR2BT%c", letters[i]), PU_CACHE),
			K_ArcadePadColormap((arcadepadact_t)acts[i]));
	}
}

// A player's card on the character select's first step (k_menudraw.c,
// M_DrawCharSelectPreview): x, y its own. The layout's name, right of the
// card's letter and under its PLAYER (lower, the song's credit crosses the
// top cards as they come in: seen 2026-12-14, captures 0086-0091); the
// gamepad; the controls' words in their colors.
void K_ArcadeDrawLayout(UINT8 num, INT32 x, INT32 y)
{
	const UINT8 layout = K_ArcadeLayoutOf(num);
	const INT32 namex = (num & 1) ? x + 22 : x + 43; // the letter is on the right for B and D

	V_DrawCenteredThinString(namex, y + 16, V_YELLOWMAP, arcade_layoutnames[layout]);

	if (arcade.saturnpad)
		K_ArcadeDrawSaturnPad(x - 14, y + 20, arcade_layoutacts[layout]); // 2 px past each side
	else
		K_ArcadeDrawModernPad(x + 1, y + 38, arcade_layoutacts[layout]);

	V_DrawThinString(x + 6, y + 78, V_GREENMAP, "GAS");
	V_DrawThinString(x + 34, y + 78, V_REDMAP, "BRAKE");
	V_DrawThinString(x + 6, y + 87, V_YELLOWMAP, "ITEM");
	V_DrawThinString(x + 34, y + 87, V_BLUEMAP, "DRIFT");
}

void K_ArcadeCharactersDone(void)
{
	UINT8 i;

	// A Guest takes its character's name.
	for (i = 0; i < setup_numplayers && i < MAXSPLITSCREENPLAYERS; i++)
	{
		const INT16 s = setup_player[i].skin;

		if (setup_player[i].profilen == PROFILE_GUEST && s >= 0 && s < numskins)
			CV_StealthSet(&cv_playername[i], skins[s]->realname);
	}

	// Each player's gamepad layout, chosen on the character select's first
	// step, then the LAN wait.
	K_ArcadeApplyLayouts();
	K_ArcadeOpenLanWait();
}

//
// The controls' test (2026-12-14, for Gibax to see them): from the arcade's
// title, its character select with P1 seated and no credit paid; P1's card
// in each layout, with the Saturn pad then the modern pad; then the title's
// service screen. With "shots", a screenshot of each. Nothing is saved and
// nothing is applied: the title follows. A command line can give it:
// +arcadecontrolstest shots.
//

static UINT8 arcade_ctltest;       // 0: off; else its step
static tic_t arcade_ctltestnext;   // the step's time
static boolean arcade_ctltestshots;
static boolean arcade_ctltestpad;  // the cabinet's own controls_pad, put back after
static INT32 arcade_ctltestdevice; // P1's device, put back after

static void K_ArcadeOpenService(void);

#define CTLTEST_SHOTS (2*NUMLAYOUTS) // the Saturn pad's, then the modern pad's

static void K_ArcadeControlsTestTick(void)
{
	const tic_t now = I_GetTime();

	if (arcade_ctltest == 0 || now < arcade_ctltestnext)
		return;

	if (arcade_ctltest == 1)
	{
		// The title, no menu over it: its character select, as a press
		// would open it, but no credit paid.
		if (gamestate != GS_TITLESCREEN || menuactive || arcade.phase != ARCADE_TITLE)
			return;

		arcade.phase = ARCADE_FLOW;
		arcade.stage = STAGE_NONE;
		K_ArcadeClearSession();
		K_ArcadeEnterMenus(&PLAY_CharSelectDef);
		arcade_ctltest = 2;
		arcade_ctltestnext = now + TICRATE;
	}
	else if (arcade_ctltest == 2)
	{
		if (currentMenu != &PLAY_CharSelectDef || menutransition.tics != 0 || menutransition.dest != 0)
			return;

		arcade_ctltestdevice = G_GetDeviceForPlayer(0);
		M_CharacterSelectSeat(0, KEYBOARD_MOUSE_DEVICE);
		arcade_ctltestpad = arcade.saturnpad;
		arcade_ctltest = 3;
		arcade_ctltestnext = now + TICRATE;
	}
	else if (arcade_ctltest < 3 + 2*CTLTEST_SHOTS)
	{
		// Two steps a picture: set it, then its screenshot a moment later.
		const UINT8 n = (UINT8)((arcade_ctltest - 3) / 2);

		if (currentMenu != &PLAY_CharSelectDef)
		{
			CONS_Alert(CONS_WARNING, "arcadecontrolstest: the character select closed\n");
			arcade.saturnpad = arcade_ctltestpad;
			G_SetDeviceForPlayer(0, arcade_ctltestdevice);
			arcade_ctltest = 0;
			return;
		}

		if ((arcade_ctltest - 3) % 2 == 0)
		{
			arcade.saturnpad = (n < NUMLAYOUTS);
			arcade.layoutpos[0] = (UINT8)(n % NUMLAYOUTS);
		}
		else if (arcade_ctltestshots)
			M_ScreenShot();

		arcade_ctltest++;
		arcade_ctltestnext = now + TICRATE/3;
	}
	else if (arcade_ctltest == 3 + 2*CTLTEST_SHOTS)
	{
		// Back to the title, as a session's end goes; nothing applied.
		arcade.saturnpad = arcade_ctltestpad;
		memset(setup_player, 0, sizeof setup_player);
		setup_numplayers = 0;
		G_SetDeviceForPlayer(0, arcade_ctltestdevice);
		K_ArcadeToTitle();
		M_ClearMenus(false);
		arcade_ctltest++;
		arcade_ctltestnext = now + TICRATE;
	}
	else if (arcade_ctltest == 4 + 2*CTLTEST_SHOTS)
	{
		if (gamestate != GS_TITLESCREEN || menuactive)
			return;

		K_ArcadeOpenService();
		arcade_ctltest++;
		arcade_ctltestnext = now + TICRATE/2;
	}
	else if (arcade_ctltest == 5 + 2*CTLTEST_SHOTS)
	{
		if (arcade_ctltestshots)
			M_ScreenShot();
		arcade_ctltest++;
		arcade_ctltestnext = now + TICRATE/3;
	}
	else
	{
		K_ArcadeToTitle();
		arcade_ctltest = 0;
		CONS_Printf("arcadecontrolstest: done\n");
	}
}

static void K_ArcadeControlsTest_f(void)
{
	if (!arcade.active)
	{
		CONS_Printf("arcadecontrolstest: the arcade mode is off\n");
		return;
	}

	arcade_ctltestshots = (COM_Argc() > 1 && !stricmp(COM_Argv(1), "shots"));
	arcade_ctltest = 1;
	arcade_ctltestnext = I_GetTime() + 2*TICRATE; // the title settled first
	CONS_Printf("arcadecontrolstest: P1's card in the %d layouts, the Saturn pad then the modern pad, then the service screen%s\n",
		NUMLAYOUTS, arcade_ctltestshots ? ", a screenshot of each" : "");
}

//
// Continue or quit (Gibax, 2026-12-10): after a Match Race or Battle round of
// the session, while there is a credit, or in free play. Continue goes on to
// the game's own map vote (spec 3: three courses and a random one); a race
// is a credit for each of the cabinet's players, nothing in free play. Quit,
// or no answer in 10 s: the title. A coin inserted meanwhile counts.
//

static boolean K_ArcadeContinueInput(INT32 ch);
static void K_ArcadeDrawContinue(void);

static menuitem_t ARCADE_ContinueMenu[] =
{
	{IT_SPACE, NULL, NULL, NULL, {NULL}, 0, 0},
};

static menu_t ARCADE_ContinueDef = {
	sizeof (ARCADE_ContinueMenu) / sizeof (menuitem_t),
	NULL,
	0,
	ARCADE_ContinueMenu,
	0, 0,
	0, 0,
	MBF_CANTRESTORE,
	NULL,
	1, 5,
	K_ArcadeDrawContinue,
	NULL,
	NULL,
	NULL,
	NULL,
	K_ArcadeContinueInput
};

static UINT8 K_ArcadeLocalPlayers(void)
{
	return (UINT8)min(splitscreen + 1, MAXSPLITSCREENPLAYERS);
}

static UINT8 K_ArcadeContinueCost(void)
{
	return arcade.freeplay ? 0 : K_ArcadeLocalPlayers();
}

static boolean K_ArcadeCanContinue(void)
{
	return (arcade.freeplay || arcade.credits >= K_ArcadeContinueCost());
}

// Over the round's end (its intermission over): the question, as the
// session's other screens open (K_ArcadeEnterMenus), the game kept as it is.
static void K_ArcadeOpenContinue(void)
{
	UINT8 i;

	G_ResetAllDeviceGameKeyDown();
	memset(menucmd, 0, sizeof menucmd);
	for (i = 0; i < MAXSPLITSCREENPLAYERS; i++)
		menucmd[i].delay = MENUDELAYTIME;

	arcade.continuing = CONTINUE_ASKING;
	arcade.continuepos = 0;

	// Its timer starts anew each round (K_ArcadeMenuTicker starts a stage's
	// timer when the stage changes).
	arcade.stage = STAGE_NONE;

	restoreMenu = NULL;
	menuactive = true;
	currentMenu = &ARCADE_ContinueDef;
	ARCADE_ContinueDef.lastOn = 0;
	M_SetupNextMenu(&ARCADE_ContinueDef, true);

	CONS_Printf("arcade: continue or quit? (%s)\n",
		K_ArcadeFollowsHost() ? "the host's game goes on without waiting" : "the game waits");
}

static void K_ArcadeCloseContinue(void)
{
	if (menuactive && currentMenu == &ARCADE_ContinueDef)
		M_ClearMenusNoTitle(false);
}

static void K_ArcadeContinueChoose(boolean go)
{
	if (go)
	{
		const UINT8 cost = K_ArcadeContinueCost();

		if (!K_ArcadeCanContinue())
		{
			S_StartSound(NULL, sfx_s3kb2);
			return;
		}

		if (cost > 0)
		{
			arcade.credits -= cost;
			K_ArcadeSaveDat();
		}

		S_StartSound(NULL, sfx_s3k63);
		CONS_Printf("arcade: continue (%u credit%s)\n", (unsigned)cost, (cost == 1) ? "" : "s");
		K_ArcadeCloseContinue();

		if (K_ArcadeFollowsHost())
		{
			arcade.continuing = CONTINUE_NONE;
			return;
		}

		// On to the vote: G_AfterIntermission, where the round stopped.
		arcade.continuing = CONTINUE_YES;
		G_AfterIntermission();
		return;
	}

	CONS_Printf("arcade: quit\n");
	K_ArcadeCloseContinue();
	arcade.continuing = CONTINUE_NONE;

	// The game's own way out (its pause menu's Exit Game): the netgame left
	// (the host's ends for all), then the title (K_ArcadeRefusesMenu).
	COM_BufAddText("exitgame\n");
}

// No answer: the title. A cabinet that joined follows its host.
static void K_ArcadeContinueTimeUp(void)
{
	if (K_ArcadeFollowsHost())
	{
		CONS_Printf("arcade: no answer, this cabinet follows its host\n");
		K_ArcadeCloseContinue();
		arcade.continuing = CONTINUE_NONE;
		return;
	}

	CONS_Printf("arcade: no answer\n");
	K_ArcadeContinueChoose(false);
}

// A Match Race's map vote is over, its race about to load: its bots, from
// the cabinet's settings (Gibax, 2026-12-13). The game adds them as the map
// loads (K_UpdateMatchRaceBots), on every machine, from the synced bot level
// (cv_kartbot) and players' cap (cv_maxplayers): the host sets both, its
// own settings for everyone, sent ahead of the map. The people are counted
// now, those who joined during the vote too. The bots fill the race up to
// match_players (Gibax, 2026-12-14: "tu mets 8 joueurs, si t'as un joueur tu
// remplis avec 7 bots, sinon si t'en as 2 tu remplis avec 6 bots"): none
// when the people fill it, and never a person less.
void K_ArcadeRoundBots(void)
{
	UINT8 i, people = 0, level, total;

	if (!K_ArcadeInSession() || !server || gamestate != GS_VOTING
		|| grandprixinfo.gp || modeattacking != ATTACKING_NONE || gametype != GT_RACE)
		return;

	for (i = 0; i < MAXPLAYERS; i++)
	{
		if (playeringame[i] && !players[i].bot)
			people++;
	}

	level = (people > 1 && !arcade.botstogether) ? 0 : arcade.botlevel;
	total = (UINT8)min(MAXPLAYERS, max(arcade.players, people));

	if (level > 0)
		CV_SetValue(&cv_maxplayers, total);
	CV_SetValue(&cv_kartbot, level);

	if (level > 0)
		CONS_Printf("arcade: the race's bots: %u, level %u (%u %s, %u racers in all)\n",
			(unsigned)(total - people), (unsigned)level,
			(unsigned)people, (people == 1) ? "person" : "people", (unsigned)total);
	else
		CONS_Printf("arcade: the race's bots: none\n");
}

boolean K_ArcadeAsksContinue(void)
{
	// After a vote, G_AfterIntermission goes on to its map. The Grand Prix
	// and the Time Attack have their own ends.
	if (!K_ArcadeInSession() || gamestate == GS_VOTING || grandprixinfo.gp
		|| modeattacking != ATTACKING_NONE || (gametype != GT_RACE && gametype != GT_BATTLE))
		return false;

	if (arcade.continuing == CONTINUE_YES)
	{
		// Answered: the vote, as the game's own advancemap 3 gives it.
		arcade.continuing = CONTINUE_NONE;
		if (server)
			nextmapoverride = NEXTMAP_VOTING + 1;
		return false;
	}

	if (arcade.continuing == CONTINUE_ASKING)
		return !K_ArcadeFollowsHost();

	K_ArcadeOpenContinue();
	return !K_ArcadeFollowsHost();
}

static boolean K_ArcadeContinueInput(INT32 ch)
{
	const UINT8 n = K_ArcadeLocalPlayers();
	UINT8 i;

	(void)ch;

	// Not answered blind, under a reveal (K_ArcadeResponder skips it).
	if (K_ArcadeRevealOn())
		return true;

	// Any of the cabinet's players moves the one cursor, and answers.
	for (i = 0; i < n; i++)
	{
		if (menucmd[i].delay > 0)
			continue;

		if (menucmd[i].dpad_ud != 0)
		{
			arcade.continuepos ^= 1;
			S_StartSound(NULL, sfx_s3k5b);
			M_SetMenuDelay(i);
		}
		else if (M_MenuConfirmPressed(i) || M_MenuButtonPressed(i, MBT_START))
		{
			M_SetMenuDelay(i);
			K_ArcadeContinueChoose(arcade.continuepos == 0);
			return true;
		}
	}

	return true;
}

static void K_ArcadeDrawContinue(void)
{
	const INT32 boxw = 200, boxh = 92;
	const INT32 x = (BASEVIDWIDTH - boxw)/2, y = 54;
	const boolean can = K_ArcadeCanContinue();
	const UINT8 cost = K_ArcadeContinueCost();
	UINT8 i;

	// The round's screen is gone (Y_EndIntermission): a black one.
	V_DrawFill(0, 0, BASEVIDWIDTH, BASEVIDHEIGHT, 31);

	V_DrawFill(x, y, boxw, boxh, 159);
	V_DrawCenteredMenuString(BASEVIDWIDTH/2, y + 8, V_YELLOWMAP, "CONTINUE?");

	for (i = 0; i < 2; i++)
	{
		const INT32 ly = y + 32 + i*16;
		INT32 f = (arcade.continuepos == i) ? V_YELLOWMAP : 0;

		if (i == 0 && !can)
			f = V_GRAYMAP;

		if (arcade.continuepos == i)
			V_DrawThinString(x + 22, ly, f, ">");

		V_DrawThinString(x + 32, ly, f, (i == 0) ? "CONTINUE" : "QUIT");

		if (i == 0)
		{
			V_DrawRightAlignedThinString(x + boxw - 16, ly, f,
				(cost == 0) ? "FREE PLAY"
				: va("%u CREDIT%s", (unsigned)cost, (cost == 1) ? "" : "S"));
		}
	}

	if (!can)
	{
		if (K_ArcadeBlinkOn())
			V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 14, V_YELLOWMAP, "INSERT COIN");
	}
	else if (K_ArcadeFollowsHost())
		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 14, V_GRAYMAP, "THE HOST PICKS WHAT COMES NEXT");
}

//
// The rules over the game's menus
//

boolean K_ArcadeRefusesMenu(void)
{
	if (!arcade.active)
		return false;

	// No main menu, no pause. A game over, its menu is the title.
	restoreMenu = NULL;

	if (!menuactive && !Playing() && !demo.playback && gamestate != GS_TITLESCREEN)
	{
		K_ArcadeToTitle();
		D_StartTitle();
	}

	return true;
}

static arcadestage_t K_ArcadeStageOf(const menu_t *m)
{
	if (m == &PLAY_CharSelectDef)
		return STAGE_CHARS;
	if (m == &ARCADE_LanDef)
		return STAGE_LAN;
	if (m == &ARCADE_ModeDef)
		return STAGE_MODE;
	if (m == &ARCADE_GpLevelDef)
		return STAGE_GPLEVEL;
	if (m == &PLAY_CupSelectDef || m == &PLAY_LevelSelectDef || m == &PLAY_TimeAttackDef)
		return STAGE_COURSE;
	if (m == &ARCADE_ContinueDef)
		return STAGE_CONTINUE;
	return STAGE_NONE;
}

static tic_t K_ArcadeStageTime(arcadestage_t stage)
{
	switch (stage)
	{
		case STAGE_CHARS: return ARCADE_CHARSTIME;
		case STAGE_LAN: return ARCADE_LANTIME;
		case STAGE_MODE: return ARCADE_MODETIME;
		case STAGE_GPLEVEL: return ARCADE_GPLEVELTIME;
		case STAGE_COURSE: return ARCADE_COURSETIME;
		case STAGE_CONTINUE: return ARCADE_CONTINUETIME;
		default: return 0;
	}
}

void K_ArcadeMenuTicker(void)
{
	arcadestage_t stage;

	K_ArcadeControlsTestTick();

	if (!arcade.active || arcade.phase != ARCADE_FLOW || !menuactive)
		return;

	// Not while a screen gives way to the next, nor over a message.
	if (menutransition.tics != 0 || menutransition.dest != 0 || menumessage.active)
		return;

	stage = K_ArcadeStageOf(currentMenu);
	if (stage == STAGE_NONE)
		return;

	// A cabinet that joined: its host's vote or race has begun, its
	// question is over (it stays in the game).
	if (stage == STAGE_CONTINUE && K_ArcadeFollowsHost()
		&& gamestate != GS_INTERMISSION && gamestate != GS_WAITINGPLAYERS)
	{
		CONS_Printf("arcade: the host went on, this cabinet with it\n");
		K_ArcadeCloseContinue();
		arcade.continuing = CONTINUE_NONE;
		return;
	}

	// A cabinet in a host's lobby: the host's map vote or course has begun
	// (its game no longer waits for a map), its lobby screens close.
	if ((stage == STAGE_LAN || stage == STAGE_MODE) && K_ArcadeFollowsHost()
		&& gamestate != GS_WAITINGPLAYERS)
	{
		CONS_Printf("arcade: LAN: the host's game has begun, this cabinet in it\n");
		arcade.lanlobby = arcade.netvote = false;
		M_ClearMenusNoTitle(false);
		arcade.stage = STAGE_NONE;
		return;
	}

	// A new stage starts its timer. The cup, the course and the time attack
	// screen are one stage, one timer.
	if (stage != arcade.stage)
	{
		arcade.stage = stage;
		arcade.stageleft = K_ArcadeStageTime(stage);
		arcade.lanask = 0;

		// The game's list keeps the last game this machine joined, its own
		// hosted games too: a connection asks its server's info (the
		// client's search, CL_ConnectToServer), which puts it in the list,
		// and nothing takes it out after the game. The search only asks
		// while the list is empty, so every session after the first "found"
		// this cabinet's own closed game and tried to join it (test of
		// 2026-12-13: "LAN: joining" its own server name, then "Network game
		// synchronization aborted"). Each wait starts from an empty list.
		if (stage == STAGE_LAN && !arcade.lanlobby && !arcade.lanjoining)
		{
			arcade.lansearch = ARCADE_LANSEARCHTIME;
			K_ArcadeLanAsk();
		}
	}

	if (stage == STAGE_LAN)
		K_ArcadeLanSearch();

	// The continue question's time waits while a reveal hides it.
	if (K_ArcadeRevealOn())
		return;

	if (arcade.stageleft > 0)
	{
		arcade.stageleft--;
		return;
	}

	// The time is up: the choice at hand is made.
	switch (stage)
	{
		case STAGE_CHARS:
			M_CharacterSelectForceReady();
			break;

		case STAGE_LAN:
			// Once; again a second later if the screen is still there.
			K_ArcadeLanDecide();
			arcade.stageleft = TICRATE;
			break;

		case STAGE_MODE:
			// Once; again a second later if the mode's screen is still there.
			// A LAN lobby's: the host counts, the others hear what won.
			if (arcade.netvote)
				K_ArcadeLobbyResolve();
			else
				K_ArcadeModeResolve();
			arcade.stageleft = TICRATE;
			break;

		case STAGE_GPLEVEL:
			// Once; again a second later if the screen is still there.
			K_ArcadeGpLevelDone();
			arcade.stageleft = TICRATE;
			break;

		case STAGE_COURSE:
			// The first player's confirm, pressed for them each time the
			// menu takes one, until the race starts.
			if (menucmd[0].delay == 0 && !menutyping.active)
			{
				menucmd[0].buttons |= MBT_A;
				menucmd[0].buttonsHeld &= ~MBT_A;
			}
			break;

		case STAGE_CONTINUE:
			K_ArcadeContinueTimeUp();
			break;

		default:
			break;
	}
}

//
// The service screen
//

static void K_ArcadeServiceChoose(void)
{
	switch ((arcadeserviceitem_t)arcade.serviceitem)
	{
		case SERVICE_MODE:
			arcade.freeplay = !arcade.freeplay;
			K_ArcadeSetIniValue("mode", arcade.freeplay ? "freeplay" : "coin");
			break;

		case SERVICE_COINS:
		{
			char n[4];
			arcade.coinspercredit = (UINT8)((arcade.coinspercredit % 9) + 1);
			snprintf(n, sizeof n, "%u", (unsigned)arcade.coinspercredit);
			K_ArcadeSetIniValue("coins_per_credit", n);
			break;
		}

		case SERVICE_CLEAR:
			arcade.credits = arcade.coins = 0;
			K_ArcadeSaveDat();
			break;

		case SERVICE_BOTS:
		{
			char n[8];
			arcade.botlevel = (UINT8)((arcade.botlevel + 1) % (MAXBOTDIFFICULTY + 1));
			snprintf(n, sizeof n, "%u", (unsigned)arcade.botlevel);
			K_ArcadeSetIniValue("match_bots", arcade.botlevel ? n : "off");
			break;
		}

		case SERVICE_PLAYERS:
		{
			// 2 to MAXPLAYERS, then 2 again.
			char n[8];
			arcade.players = (UINT8)((arcade.players >= MAXPLAYERS || arcade.players < 2) ? 2 : arcade.players + 1);
			snprintf(n, sizeof n, "%u", (unsigned)arcade.players);
			K_ArcadeSetIniValue("match_players", n);
			break;
		}

		case SERVICE_BOTSTOGETHER:
			arcade.botstogether = !arcade.botstogether;
			K_ArcadeSetIniValue("match_bots_together", arcade.botstogether ? "yes" : "no");
			break;

		case SERVICE_VOICECHOICE:
			arcade.voicechoice = !arcade.voicechoice;
			K_ArcadeSetIniValue("voice_choice", arcade.voicechoice ? "yes" : "default");
			break;

		case SERVICE_VOICE:
		{
			// Default, then each dub loaded, then Default again.
			INT32 i = 0;

			while (dublanguage_cons_t[i].strvalue != NULL
				&& stricmp(dublanguage_cons_t[i].strvalue, cv_voicelanguage.string))
				i++;

			if (dublanguage_cons_t[i].strvalue == NULL || dublanguage_cons_t[i + 1].strvalue == NULL)
				i = 0;
			else
				i++;

			strlcpy(arcade.voice, dublanguage_cons_t[i].strvalue, sizeof arcade.voice);
			CV_StealthSet(&cv_voicelanguage, arcade.voice);
			K_ArcadeSetIniValue("default_voice", arcade.voice);
			break;
		}

		case SERVICE_TILT:
			arcade.screentilt = !arcade.screentilt;
			K_ArcadeScreenTilt();
			K_ArcadeSetIniValue("screen_tilt", arcade.screentilt ? "yes" : "no");
			break;

		case SERVICE_NORMAL:
			K_ArcadeToNormalGame();
			return;

		case SERVICE_QUIT:
			K_ArcadeQuit();
			return;

		case SERVICE_RETURN:
		default:
			K_ArcadeToTitle();
			S_StartSound(NULL, sfx_s3k63);
			return;
	}

	S_StartSound(NULL, sfx_s3k5b);
}

static void K_ArcadeServicePress(INT32 keynum)
{
	const boolean up = (keynum == KEY_UPARROW || keynum == KEY_JOY1+11); // D-PAD UP
	const boolean down = (keynum == KEY_DOWNARROW || keynum == KEY_JOY1+12) // D-PAD DOWN
		|| K_ArcadeHasKey(&arcade.test, keynum);
	const boolean choose = K_ArcadeHasKey(&arcade.start, keynum)
		|| keynum == KEY_ENTER || keynum == KEY_JOY1+0; // A BUTTON

	if (up)
	{
		arcade.serviceitem = (UINT8)((arcade.serviceitem + NUMSERVICEITEMS - 1) % NUMSERVICEITEMS);
		S_StartSound(NULL, sfx_s3k5b);
	}
	else if (down)
	{
		arcade.serviceitem = (UINT8)((arcade.serviceitem + 1) % NUMSERVICEITEMS);
		S_StartSound(NULL, sfx_s3k5b);
	}
	else if (choose)
		K_ArcadeServiceChoose();
}

static void K_ArcadeOpenService(void)
{
	arcade.phase = ARCADE_SERVICE;
	arcade.serviceitem = 0;
	S_StartSound(NULL, sfx_s3k63);
}

//
// Input and ticks
//

boolean K_ArcadeCoinResponder(event_t *ev)
{
	if (!arcade.active || ev->type != ev_keydown || ev->data2) // not a held key's repeat
		return false;

	if (!K_ArcadeHasKey(&arcade.coin, ev->data1))
		return false;

	// Typed in the chat or a menu's box, it is a character, not a coin. (The
	// console's own keys never reach here.)
	if (chat_on || menutyping.active)
		return false;

	// A credit, and nothing else: a button pressed with a credit goes on.
	K_ArcadeCoin(ev->data1);
	return true;
}

// A button: a key of the keyboard or a controller's, not the mouse's nor a
// stick's.
static boolean K_ArcadeIsButton(INT32 keynum)
{
	return (keynum > 0 && keynum < KEY_AXIS1);
}

boolean K_ArcadeResponder(event_t *ev)
{
	boolean title, attract;
	INT32 keynum;

	if (!arcade.active)
		return false;

	// The console is the operator's: what is typed there is not the cabinet's.
	if (CON_Ready() || chat_on || menutyping.active)
		return false;

	keynum = (ev->type == ev_keydown) ? ev->data1 : 0;

	// (The coin was counted before, in K_ArcadeCoinResponder.)

	// A reveal on the screen: a player's button hurries it (to its
	// explosion, then to the next), and does nothing else.
	if (K_ArcadeRevealOn() && ev->type == ev_keydown && !ev->data2
		&& keynum != KEY_F3 && keynum != KEY_F11 && !K_ArcadeHasKey(&arcade.test, keynum)
		&& (K_ArcadeHasKey(&arcade.start, keynum) || K_ArcadeIsButton(keynum)))
	{
		K_ArcadeRevealSkip();
		return true;
	}

	// The LAN wait: the operator's Start keys go on (the menu takes the
	// players' confirm and Start).
	if (menuactive && arcade.phase == ARCADE_FLOW && currentMenu == &ARCADE_LanDef)
	{
		if (ev->type == ev_keydown && !ev->data2 && K_ArcadeHasKey(&arcade.start, keynum))
		{
			K_ArcadeLanGo();
			return true;
		}

		return false;
	}

	title = (gamestate == GS_TITLESCREEN && !menuactive);
	attract = (demo.playback && demo.attract == DEMO_ATTRACT_TITLE);

	// The session's screens and its game are the game's own; its menus and
	// its pause are refused in M_StartControlPanel and M_GoBack.
	if (!title && !attract)
		return false;

	// The game's own: the controllers coming and going.
	if (ev->type == ev_gamepad_device_added || ev->type == ev_gamepad_device_removed)
		return false;

	if (ev->type == ev_keydown && !ev->data2)
	{
		const boolean test = K_ArcadeHasKey(&arcade.test, keynum);

		// On the attract and the title, any button of any device goes on,
		// as in the game (G_Responder: "any other key pops up menu"); in
		// coin mode, once there is a credit (Gibax, 2026-12-10).
		const boolean start = K_ArcadeHasKey(&arcade.start, keynum)
			|| ((arcade.freeplay || arcade.credits > 0) && !test && K_ArcadeIsButton(keynum));

		// The HUD and fullscreen toggles.
		if (keynum == KEY_F3 || keynum == KEY_F11)
			return false;

		if (attract)
		{
			if (start || test)
			{
				arcade.pendingstart = start;
				arcade.pendingtest = test;
				arcade.pendingdevice = ev->device;
				G_CheckDemoStatus();
			}
		}
		else switch (arcade.phase)
		{
			case ARCADE_TITLE:
				// The session starts on the title's next tic, out of the
				// event loop, the way an attract demo's press does.
				if (test)
					K_ArcadeOpenService();
				else if (start && !arcade.pendingstart)
				{
					arcade.pendingstart = true;
					arcade.pendingdevice = ev->device;
				}
				break;

			case ARCADE_SERVICE:
				K_ArcadeServicePress(keynum);
				break;

			default:
				break;
		}
	}

	// Everything else on the arcade's title stays there: no menu opens, and
	// an attract demo plays on.
	return true;
}

void K_ArcadeTitleTicker(void)
{
	K_ArcadeControlsTestTick();

	if (!arcade.active || gamestate != GS_TITLESCREEN || menuactive)
		return;

	// Back from a session, its game over: the title is the attract's again.
	if (arcade.phase == ARCADE_FLOW)
		K_ArcadeToTitle();

	if (arcade.pendingtest)
	{
		arcade.pendingstart = arcade.pendingtest = false;
		K_ArcadeOpenService();
	}
	else if (arcade.pendingstart)
	{
		arcade.pendingstart = false;
		if (arcade.phase == ARCADE_TITLE)
			K_ArcadeStartSession(arcade.pendingdevice);
	}
}

//
// Drawing
//

static boolean K_ArcadeBlinkOn(void)
{
	// Half a second on, half a second off.
	return (((I_GetTime() / (TICRATE/2)) & 1) == 0);
}

static void K_ArcadeDrawLevel(void)
{
	const INT32 f = V_SNAPTOTOP|V_SNAPTOLEFT;
	const INT32 barw = 80;
	UINT8 level, state;
	UINT32 into, cost;
	INT32 fill;

	K_ArcadeLevelForXP(arcade.xp, &level, &state, &into, &cost);

	V_DrawMenuString(8, 8, f, va("LVL %u", (unsigned)level));
	V_DrawThinString(8, 22, f|V_YELLOWMAP, va("STATE %u", (unsigned)state));

	fill = (cost > 0) ? (INT32)(((UINT64)barw * into) / cost) : barw;
	V_DrawFill(8, 34, barw + 2, 6, 31|f);
	if (fill > 0)
		V_DrawFill(9, 35, fill, 4, orangemap[0]|f);

	V_DrawThinString(8, 42, f,
		(cost > 0) ? va("%u / %u XP", (unsigned)into, (unsigned)cost) : "MAX");

	// What the last level gave.
	if (arcade.news[0] != '\0')
		V_DrawThinString(8, 54, f|V_GREENMAP, arcade.news);
}

// The title's logo lifted (f_finale.c), and PRESS START then the credits
// under it, centered (Gibax, 2026-12-14: "Bouge le crédit/freeplay en
// dessous de press any button, que tu bouge un peu en dessous du titre").
// The stock logo goes down to y 197 (KTSBUMPR1: its letters end there), so
// it rises 26 pixels, about Worldwide's 24 for its banner: PRESS START at
// 174, the credits at 187.
#define ARCADE_TITLE_LOGOLIFT 26
#define ARCADE_PRESSSTART_Y (BASEVIDHEIGHT - 26)
#define ARCADE_TITLECREDITS_Y (BASEVIDHEIGHT - 13)

INT32 K_ArcadeTitleLogoLift(void)
{
	return arcade.active ? ARCADE_TITLE_LOGOLIFT : 0;
}

// The credits: under PRESS START on the title and its demos, in the bottom
// right corner on the session's screens.
static void K_ArcadeDrawCredits(boolean title)
{
	const INT32 f = V_SNAPTOBOTTOM|(title ? 0 : V_SNAPTORIGHT);
	// Off the title, above the game's frame counter (showfps), which takes
	// the bottom right corner: in the first test it hid FREE PLAY.
	const INT32 x = title ? BASEVIDWIDTH/2 : BASEVIDWIDTH - 8;
	const INT32 y = title ? ARCADE_TITLECREDITS_Y : BASEVIDHEIGHT - 26;
	const char *text;

	if (arcade.freeplay)
		text = "FREE PLAY";
	else if (arcade.coins > 0)
		text = va("CREDIT %u  %u/%u", (unsigned)arcade.credits, (unsigned)arcade.coins, (unsigned)arcade.coinspercredit);
	else
		text = va("CREDIT %u", (unsigned)arcade.credits);

	if (title)
		V_DrawCenteredThinString(x, y, f, text);
	else
		V_DrawRightAlignedThinString(x, y, f, text);
}

static void K_ArcadeDrawPressStart(void)
{
	if (K_ArcadeBlinkOn())
	{
		V_DrawCenteredMenuString(BASEVIDWIDTH/2, ARCADE_PRESSSTART_Y, V_SNAPTOBOTTOM,
			arcade.freeplay ? "PRESS START"
			: (arcade.credits > 0) ? "PRESS ANY BUTTON" : "INSERT COIN");
	}
}

static void K_ArcadeUpper(char *out, size_t size, const char *in);

static void K_ArcadeDrawService(void)
{
	// The items' lines, the title above and the help below them.
	const INT32 boxw = 220, boxh = 26 + NUMSERVICEITEMS*12 + 22;
	const INT32 x = (BASEVIDWIDTH - boxw)/2, y = max(0, (BASEVIDHEIGHT - boxh)/2);
	UINT8 i;

	V_DrawFill(x, y, boxw, boxh, 159);
	V_DrawCenteredMenuString(BASEVIDWIDTH/2, y + 6, V_YELLOWMAP, "SERVICE");

	for (i = 0; i < NUMSERVICEITEMS; i++)
	{
		const INT32 ly = y + 26 + i*12;
		const INT32 hl = (i == arcade.serviceitem) ? V_YELLOWMAP : 0;
		const char *label = "";
		const char *value = NULL;

		switch ((arcadeserviceitem_t)i)
		{
			case SERVICE_MODE:
				label = "MODE";
				value = arcade.freeplay ? "FREE PLAY" : "COIN";
				break;
			case SERVICE_COINS:
				label = "COINS PER CREDIT";
				value = va("%u", (unsigned)arcade.coinspercredit);
				break;
			case SERVICE_CLEAR:
				label = "CLEAR CREDITS";
				value = va("%u", (unsigned)arcade.credits);
				break;
			case SERVICE_BOTS:
				label = "MATCH RACE BOTS";
				value = (arcade.botlevel == 0) ? "OFF"
					: (arcade.botlevel >= MAXBOTDIFFICULTY) ? "LV.MAX"
					: va("LV.%u", (unsigned)arcade.botlevel);
				break;
			case SERVICE_PLAYERS:
				label = "RACERS IN ALL";
				value = va("%u", (unsigned)arcade.players);
				break;
			case SERVICE_BOTSTOGETHER:
				label = "BOTS WITH 2+ PLAYERS";
				value = arcade.botstogether ? "YES" : "NO";
				break;
			case SERVICE_VOICECHOICE:
				label = "PLAYERS CHOOSE VOICE";
				value = arcade.voicechoice ? "YES" : "DEFAULT";
				break;
			case SERVICE_VOICE:
			{
				static char name[32];
				K_ArcadeUpper(name, sizeof name, cv_voicelanguage.string);
				label = "DEFAULT VOICE";
				value = name;
				break;
			}
			case SERVICE_TILT:
				label = "SCREEN TILT";
				value = arcade.screentilt ? "ON" : "OFF";
				break;
			case SERVICE_NORMAL:
				label = "NORMAL GAME";
				break;
			case SERVICE_QUIT:
				label = "QUIT THE GAME";
				break;
			case SERVICE_RETURN:
			default:
				label = "RETURN";
				break;
		}

		if (i == arcade.serviceitem)
			V_DrawThinString(x + 8, ly, hl, ">");
		V_DrawThinString(x + 18, ly, hl, label);
		if (value != NULL)
			V_DrawRightAlignedThinString(x + boxw - 12, ly, hl, value);
	}

	V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 12, V_GRAYMAP, "TEST: NEXT   START: CHOOSE");
}

//
// The reveals' screen (see K_ArcadeRevealAdd). Everything from the game's
// own graphics: the item capsule's glass (ICAPA0, additive, as the game
// draws it), the robot explosion (BOM1), the menus' "?" static (ICONST),
// the characters' and followers' sprites, the cups' icons. Its clock is
// I_GetTime (35 a second) from its first frame on the screen.
//
#define ARCADE_REVEAL_ROULETTE (8*TICRATE/5) // a follower's roulette, to its explosion
#define ARCADE_REVEAL_SHAKE (6*TICRATE/5)    // the other capsules shake, to theirs
#define ARCADE_REVEAL_HOLD (3*TICRATE)       // the prize, after the explosion
#define ARCADE_REVEAL_MINHOLD (TICRATE/3)    // before a button goes on to the next
#define ARCADE_REVEAL_STEPS 16               // the roulette's pictures
#define ARCADE_REVEAL_BOOMTICS 3             // each of BOM1's 6 pictures

static tic_t K_ArcadeRevealPop(const arcadereveal_t *r)
{
	return (r->kind == REVEAL_FOLLOWER) ? ARCADE_REVEAL_ROULETTE : ARCADE_REVEAL_SHAKE;
}

// Where a reveal may cover the screen: the intermission, the podium, the
// continue question (its time waits), the title and its demos. Elsewhere --
// the vote, a race, a menu -- it waits, and starts again from its capsule.
static boolean K_ArcadeRevealPlace(void)
{
	if (!arcade.active || arcade.phase == ARCADE_SERVICE)
		return false;

	if (menuactive)
		return (currentMenu == &ARCADE_ContinueDef);

	if (demo.playback)
		return (demo.attract == DEMO_ATTRACT_TITLE);

	return (gamestate == GS_INTERMISSION || gamestate == GS_CEREMONY || gamestate == GS_TITLESCREEN);
}

static boolean K_ArcadeRevealOn(void)
{
	return (arcade_numreveals > 0 && arcade_revealstart != 0 && K_ArcadeRevealPlace());
}

boolean K_ArcadeRevealShown(void)
{
	return (arcade_numreveals > 0 && !arcade_revealtitleshot && K_ArcadeRevealPlace());
}

static void K_ArcadeRevealNext(void)
{
	if (arcade_numreveals == 0)
		return;

	arcade_numreveals--;
	memmove(&arcade_reveals[0], &arcade_reveals[1], arcade_numreveals * sizeof *arcade_reveals);
	arcade_revealstart = 0;

	if (arcade_numreveals == 0)
		arcade_revealshots = false; // the test's, for its reveals only
}

// A player's button: to the explosion; once the prize has been seen a
// moment, to the next.
static void K_ArcadeRevealSkip(void)
{
	const tic_t now = I_GetTime();
	const tic_t pop = K_ArcadeRevealPop(&arcade_reveals[0]);
	const tic_t e = now - arcade_revealstart;

	if (e < pop)
	{
		arcade_revealstart = now - pop;
		if (arcade_revealstart == 0)
			arcade_revealstart = 1;
	}
	else if (e >= pop + ARCADE_REVEAL_MINHOLD)
		K_ArcadeRevealNext();
}

// A character standing (its menu sprite, SPR2_STIN), feet at x, y.
static void K_ArcadeDrawSkin(INT32 x, INT32 y, fixed_t scale, INT32 skin, UINT32 frame, INT32 flags, UINT8 *colormap)
{
	spritedef_t *sprdef;
	spriteframe_t *sprframe;
	const UINT8 rotation = 1;

	if (skin < 0 || skin >= numskins)
		return;

	sprdef = &skins[skin]->sprites[P_GetSkinSprite2(skins[skin], SPR2_STIN, NULL)];
	if (sprdef->numframes == 0)
		return;

	sprframe = &sprdef->spriteframes[frame % sprdef->numframes];
	if (sprframe->flip & (1<<rotation))
		flags ^= V_FLIP;

	V_DrawFixedPatch(x<<FRACBITS, y<<FRACBITS, FixedMul(scale, skins[skin]->highresscale), flags,
		W_CachePatchNum(sprframe->lumppat[rotation], PU_CACHE), colormap);
}

// A follower in its menu pose and color, bobbing as in the menus, feet
// near x, y (M_DrawFollowerSprite's, which k_menudraw.c keeps to itself).
static void K_ArcadeDrawFollower(INT32 x, INT32 y, fixed_t scale, INT32 f, tic_t t, INT32 flags, UINT8 *colormap)
{
	follower_t *fl;
	state_t *st;
	spritedef_t *sprdef;
	spriteframe_t *sprframe;
	UINT32 frame;
	fixed_t bob;
	const UINT8 rotation = 1;

	if (f < 0 || f >= numfollowers)
		return;

	fl = &followers[f];
	st = &states[fl->followstate];
	sprdef = &sprites[st->sprite];
	if (sprdef->numframes == 0)
		return;

	frame = st->frame & FF_FRAMEMASK;
	if (frame >= sprdef->numframes)
		frame = 0;
	sprframe = &sprdef->spriteframes[frame];
	if (sprframe->flip & (1<<rotation))
		flags ^= V_FLIP;

	if (colormap == NULL)
		colormap = R_GetTranslationColormap(TC_DEFAULT,
			K_GetEffectiveFollowerColor(fl->defaultcolor, fl, SKINCOLOR_BLUE, skins[0]), GTC_MENUCACHE);

	bob = FixedMul(fl->bobamp, FINESINE(((FixedMul(4 * M_TAU_FIXED, fl->bobspeed) * t) >> ANGLETOFINESHIFT) & FINEMASK));

	V_DrawFixedPatch(x<<FRACBITS, ((y - 12)<<FRACBITS) + bob, FixedMul(scale, fl->scale), flags,
		W_CachePatchNum(sprframe->lumppat[rotation], PU_CACHE), colormap);
}

// A patch centered on x, y.
static void K_ArcadeDrawCentered(INT32 x, INT32 y, fixed_t scale, INT32 flags, patch_t *patch, UINT8 *colormap)
{
	V_DrawFixedPatch((x<<FRACBITS) - (patch->width - 2*patch->leftoffset) * scale / 2,
		(y<<FRACBITS) - (patch->height - 2*patch->topoffset) * scale / 2,
		scale, flags, patch, colormap);
}

// A color's ramp, left to right.
static void K_ArcadeDrawSwatch(INT32 x, INT32 y, INT32 w, INT32 h, INT32 color, boolean dark)
{
	INT32 i;

	for (i = 0; i < COLORRAMPSIZE; i++)
	{
		const INT32 x0 = x + (w * i) / COLORRAMPSIZE, x1 = x + (w * (i + 1)) / COLORRAMPSIZE;
		V_DrawFill(x0, y, x1 - x0, h, dark ? 31 : skincolors[color].ramp[i]);
	}
}

static void K_ArcadeUpper(char *out, size_t size, const char *in)
{
	size_t i;

	for (i = 0; i + 1 < size && in[i] != '\0'; i++)
		out[i] = (in[i] == '_') ? ' ' : (char)toupper((unsigned char)in[i]);
	out[i] = '\0';
}

// The last level's everything: the characters' faces, five at a time,
// going by.
static void K_ArcadeDrawFaces(INT32 x, INT32 y, tic_t e, fixed_t grow)
{
	INT32 i;

	if (numskins <= 0)
		return;

	for (i = 0; i < 5; i++)
	{
		const INT32 s = (INT32)((e / 6 + (tic_t)i * 7) % (tic_t)numskins);
		patch_t *face = faceprefix[s][FACE_WANTED];

		if (face == NULL)
			continue;

		K_ArcadeDrawCentered(x + (i - 2) * 38, y, grow, 0, face,
			R_GetTranslationColormap(s, skins[s]->prefcolor, GTC_MENUCACHE));
	}
}

// The prize in the capsule: the static before the explosion, itself after,
// grown from half its size.
static void K_ArcadeDrawPrize(const arcadereveal_t *r, INT32 x, INT32 y, tic_t e, tic_t pop, INT32 step)
{
	const fixed_t grow = min(FRACUNIT, FRACUNIT/2 + (fixed_t)(e - pop) * (FRACUNIT/12));

	// Nothing to recognize before the explosion: the same static in the
	// capsule, whatever the prize (Gibax, 2026-12-14: "mets l'écran brouillé
	// sur tous les trucs à unlock" -- the follower and Shadow's silhouette
	// gave themselves away). A follower's roulette changes it at each of its
	// steps, slower and slower, in time with their ticks.
	if (e < pop)
	{
		const UINT32 frame = (r->kind == REVEAL_FOLLOWER) ? (UINT32)max(0, step) : (UINT32)(e / 2);

		K_ArcadeDrawCentered(x, y, 3*FRACUNIT, 0,
			W_CachePatchName(va("ICONST0%u", (unsigned)(1 + frame % 4)), PU_CACHE), NULL);
		return;
	}

	switch (r->kind)
	{
		case REVEAL_FOLLOWER:
			K_ArcadeDrawFollower(x, y + 24, FixedMul(2*FRACUNIT, grow),
				M_UnlockableFollowerNum(&unlockables[r->prize]), e, 0, NULL);
			break;

		case REVEAL_LEVEL:
		{
			const INT32 color = (r->color >= 0) ? M_UnlockableColorNum(&unlockables[r->color]) : SKINCOLOR_NONE;

			if (r->all || r->prize < 0)
			{
				if (r->all)
					K_ArcadeDrawFaces(x, y, e, grow);
				else if (color > SKINCOLOR_NONE)
					K_ArcadeDrawSwatch(x - 32, y - 16, 64, 32, color, false);
			}
			else if (unlockables[r->prize].type == SECRET_SKIN)
			{
				const INT32 s = M_UnlockableSkinNum(&unlockables[r->prize]);
				UINT8 *colormap = NULL;

				if (s >= 0 && s < numskins)
					colormap = R_GetTranslationColormap(s,
						(color > SKINCOLOR_NONE) ? color : skins[s]->prefcolor, GTC_MENUCACHE);

				K_ArcadeDrawSkin(x, y + 32, FixedMul(3*FRACUNIT/2, grow), s, e / 4, 0, colormap);
			}
			else if (unlockables[r->prize].type == SECRET_CUP)
			{
				cupheader_t *cup = M_UnlockableCup(&unlockables[r->prize]);

				if (cup != NULL)
				{
					K_ArcadeDrawCentered(x, y, FixedMul(2*FRACUNIT, grow), 0,
						W_CachePatchName(cup->icon, PU_CACHE), NULL);
					K_ArcadeDrawCentered(x, y, FixedMul(2*FRACUNIT, grow), 0,
						W_CachePatchName("CUPBOX", PU_CACHE), NULL);
				}
			}
			break;
		}

		case REVEAL_SECRET:
		{
			const INT32 s = M_UnlockableSkinNum(&unlockables[r->prize]);
			UINT8 *colormap = NULL;

			if (s >= 0 && s < numskins)
				colormap = R_GetTranslationColormap(s, skins[s]->prefcolor, GTC_MENUCACHE);

			K_ArcadeDrawSkin(x, y + 32, FixedMul(3*FRACUNIT/2, grow), s, e / 4, 0, colormap);
			break;
		}

		case REVEAL_PLACE:
		{
			// The map's picture, as the menus draw it (320 by 200).
			const fixed_t w = FixedMul(112*FRACUNIT, grow);
			K_DrawMapThumbnail((x<<FRACBITS) - w/2, (y<<FRACBITS) - (w * 200 / 320) / 2, w, 0,
				M_UnlockableMapNum(&unlockables[r->prize]), NULL);
			break;
		}
	}
}

// The texts under the prize, once it is out: its name, then what goes with
// it (the level's color, the follower's XP, the find's).
static void K_ArcadeDrawRevealTexts(const arcadereveal_t *r, INT32 y)
{
	char name[64];
	const char *line2 = NULL;
	INT32 color = SKINCOLOR_NONE;

	name[0] = '\0';

	switch (r->kind)
	{
		case REVEAL_FOLLOWER:
		{
			const INT32 f = M_UnlockableFollowerNum(&unlockables[r->prize]);
			if (f >= 0 && f < numfollowers)
				K_ArcadeUpper(name, sizeof name, followers[f].name);
			if (r->tenths > 0)
				line2 = va("XP x%u.%u", (unsigned)(r->tenths / 10), (unsigned)(r->tenths % 10));
			break;
		}

		case REVEAL_LEVEL:
			if (r->color >= 0)
				color = M_UnlockableColorNum(&unlockables[r->color]);

			if (r->all)
			{
				strlcpy(name, "EVERYTHING!", sizeof name);
				line2 = "ALL CHARACTERS, CUPS, COLORS AND MAPS";
			}
			else if (r->prize >= 0)
				K_ArcadeUpper(name, sizeof name, K_ArcadeShownName(&unlockables[r->prize]));
			else if (color > SKINCOLOR_NONE)
			{
				K_ArcadeUpper(name, sizeof name, va("%s COLOR", skincolors[color].name));
				color = SKINCOLOR_NONE; // it is the name, no second line
			}
			break;

		case REVEAL_PLACE:
		{
			const UINT16 m = M_UnlockableMapNum(&unlockables[r->prize]);
			if (m < nummapheaders && mapheaderinfo[m] != NULL)
				K_ArcadeUpper(name, sizeof name, mapheaderinfo[m]->lvlttl);
			line2 = va("+%u XP  -  KEPT FOR GOOD", (unsigned)r->xp);
			break;
		}

		case REVEAL_SECRET:
			K_ArcadeUpper(name, sizeof name, K_ArcadeShownName(&unlockables[r->prize]));
			line2 = r->emeralds ? "THE 7 CHAOS EMERALDS  -  KEPT FOR GOOD"
				: "STATE 6 REACHED  -  KEPT FOR GOOD";
			break;
	}

	if (name[0] != '\0')
		V_DrawCenteredMenuString(BASEVIDWIDTH/2, y, 0, name);

	if (color > SKINCOLOR_NONE)
	{
		// The level's color: its ramp, then its name.
		char cname[MAXCOLORNAME + 16];
		INT32 tw, x;

		K_ArcadeUpper(cname, sizeof cname, va("+ %s COLOR", skincolors[color].name));
		tw = V_ThinStringWidth(cname, 0);
		x = (BASEVIDWIDTH - (40 + 6 + tw)) / 2;
		K_ArcadeDrawSwatch(x, y + 15, 40, 7, color, false);
		V_DrawThinString(x + 46, y + 14, V_GREENMAP, cname);
	}
	else if (line2 != NULL)
		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + 14, (r->kind == REVEAL_FOLLOWER) ? V_YELLOWMAP : V_GREENMAP, line2);
}

static void K_ArcadeDrawReveal(void)
{
	const arcadereveal_t *r;
	const INT32 cx = BASEVIDWIDTH/2, cy = 100; // the capsule's middle
	tic_t now, e, pop;
	INT32 step = ARCADE_REVEAL_STEPS, sx = 0;
	const char *title;

	if (arcade_numreveals == 0)
		return;

	if (!K_ArcadeRevealPlace())
	{
		arcade_revealstart = 0; // from its capsule again, when it can show
		return;
	}

	now = I_GetTime();

	// The test's first screenshot: the title as it is without a reveal, a
	// moment after it shows, PRESS START on. The reveals wait for it.
	if (arcade_revealtitleshot)
	{
		if (gamestate != GS_TITLESCREEN || menuactive || demo.playback)
			return;
		if (arcade_titleseen == 0)
			arcade_titleseen = now;
		if (now - arcade_titleseen >= 3*TICRATE/2 && K_ArcadeBlinkOn())
		{
			M_ScreenShot();
			arcade_revealtitleshot = false;
		}
		return;
	}

	if (arcade_revealstart == 0)
	{
		arcade_revealstart = now;
		arcade_revealstep = -1;
		arcade_revealsounds = 0;
		arcade_revealshot = 0;
	}

	r = &arcade_reveals[0];
	pop = K_ArcadeRevealPop(r);
	e = now - arcade_revealstart;

	if (e >= pop + ARCADE_REVEAL_HOLD)
	{
		K_ArcadeRevealNext();
		K_ArcadeDrawReveal(); // the next, from this frame on
		return;
	}

	if (e < pop)
	{
		if (r->kind == REVEAL_FOLLOWER)
		{
			// Slower and slower: the steps of e * (2 pop - e), all of them at pop.
			step = (INT32)((ARCADE_REVEAL_STEPS * e * (2 * pop - e)) / (pop * pop));
			if (step != arcade_revealstep)
			{
				arcade_revealstep = step;
				S_StartSound(NULL, (step >= ARCADE_REVEAL_STEPS - 1) ? sfx_itrolf : sfx_s3k5b);
			}
			if (e + 8 >= pop)
				sx = ((e / 2) & 1) ? 2 : -2;
		}
		else
		{
			// Harder and harder.
			sx = (INT32)(1 + (3 * e) / pop);
			if ((e / 2) & 1)
				sx = -sx;
		}
	}
	else if (arcade_revealsounds == 0)
	{
		arcade_revealsounds = 1;
		S_StartSound(NULL, sfx_s3kb4);
	}
	else if (arcade_revealsounds == 1 && e >= pop + 6)
	{
		arcade_revealsounds = 2;
		S_StartSound(NULL, (r->kind == REVEAL_FOLLOWER && r->tenths > 0) ? sfx_chchng : sfx_s3k68);
	}

	V_DrawFadeScreen(31, 9); // 90% (8 let the title's art and words through)

	switch (r->kind)
	{
		case REVEAL_FOLLOWER:
			title = (e < pop) ? "FOLLOWER CAPSULE" : (r->tenths > 0) ? "AGAIN!" : "NEW FOLLOWER!";
			break;
		case REVEAL_LEVEL:
			title = va("LVL %u!", (unsigned)r->level);
			break;
		default:
			title = (e < pop) ? "SOMETHING HIDDEN..." : "SECRET FOUND!";
			break;
	}
	V_DrawCenteredMenuString(cx, 18, V_YELLOWMAP, title);

	// The capsule's glass, until it breaks, then the prize in it, over the
	// glass: under it, it came out washed out in the first screenshots.
	if (e < pop)
		V_DrawFixedPatch((cx + sx)<<FRACBITS, (cy + 52)<<FRACBITS, FRACUNIT, V_ADD,
			W_CachePatchName("ICAPA0", PU_CACHE), NULL);
	K_ArcadeDrawPrize(r, cx + sx, cy, e, pop, step);

	// The explosion: a big one where the capsule was, small ones around it.
	if (e >= pop)
	{
		static const SINT8 around[4][3] = {{-36, -28, 2}, {38, -22, 4}, {-30, 30, 3}, {32, 26, 5}};
		const tic_t b = e - pop;
		INT32 i;

		if (b < 6 * ARCADE_REVEAL_BOOMTICS)
			V_DrawFixedPatch(cx<<FRACBITS, (cy + 40)<<FRACBITS, 2*FRACUNIT, 0,
				W_CachePatchName(va("BOM1%c0", 'A' + (char)(b / ARCADE_REVEAL_BOOMTICS)), PU_CACHE), NULL);

		for (i = 0; i < 4; i++)
		{
			const tic_t d = (tic_t)around[i][2];
			if (b >= d && b < d + 12)
				V_DrawFixedPatch((cx + around[i][0])<<FRACBITS, (cy + around[i][1] + 20)<<FRACBITS, FRACUNIT, 0,
					W_CachePatchName(va("BOM1%c0", 'A' + (char)((b - d) / 2)), PU_CACHE), NULL);
		}

		if (b >= 6)
			K_ArcadeDrawRevealTexts(r, 146);
	}

	// More to come.
	if (arcade_numreveals > 1)
		V_DrawRightAlignedThinString(BASEVIDWIDTH - 8, 18, V_GRAYMAP, va("1/%u", (unsigned)arcade_numreveals));

	// The test's screenshots, of this frame: the capsule, the explosion,
	// the prize.
	if (arcade_revealshots && arcade_revealshot < 3)
	{
		const tic_t when[3] = {pop - 10, pop + 3, pop + 40};
		if (e >= when[arcade_revealshot])
		{
			M_ScreenShot();
			arcade_revealshot = (e >= when[2]) ? 3 : (e >= when[1]) ? 2 : 1;
		}
	}
}

// The arcade's own screens over the game's.
static void K_ArcadeDrawScreens(void)
{
	boolean title, attract;

	// The session's screens: their timer, top right.
	if (menuactive)
	{
		if (arcade.phase == ARCADE_FLOW && arcade.stage != STAGE_NONE
			&& K_ArcadeStageOf(currentMenu) == arcade.stage)
		{
			V_DrawRightAlignedMenuString(BASEVIDWIDTH - 8, 6, V_SNAPTOTOP|V_SNAPTORIGHT|V_YELLOWMAP,
				va("%u", (unsigned)((arcade.stageleft + TICRATE - 1) / TICRATE)));
		}

		// The credits, while the players join, and while they choose to
		// continue.
		if (arcade.phase == ARCADE_FLOW
			&& ((arcade.stage == STAGE_CHARS && currentMenu == &PLAY_CharSelectDef)
			|| currentMenu == &ARCADE_ContinueDef))
			K_ArcadeDrawCredits(false);
		return;
	}

	title = (gamestate == GS_TITLESCREEN);
	attract = (demo.playback && demo.attract == DEMO_ATTRACT_TITLE);

	if (!title && !attract)
		return;

	// A demo draws its own race at the top left: the level is the title's.
	if (title && arcade.phase != ARCADE_SERVICE)
		K_ArcadeDrawLevel();

	if (title && arcade.phase == ARCADE_SERVICE)
		K_ArcadeDrawService();
	else if (!K_ArcadeRevealShown())
		K_ArcadeDrawPressStart(); // not under a reveal's texts

	// In the corner on the service screen, its own texts in the middle.
	K_ArcadeDrawCredits(!(title && arcade.phase == ARCADE_SERVICE));
}

void K_ArcadeDrawer(void)
{
	if (!arcade.active)
		return;

	// Every frame, whatever is on: the hours the machine is on.
	K_ArcadeUptime();

	K_ArcadeDrawScreens();

	// Over all of it: what was just won.
	K_ArcadeDrawReveal();
}
