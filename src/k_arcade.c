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
#include "d_clisrv.h" // SV_StopServer, SV_ResetServer
#include "d_main.h" // srb2home, D_StartTitle
#include "d_netcmd.h" // cv_playername
#include "doomstat.h"
#include "g_demo.h"
#include "g_game.h"
#include "g_input.h"
#include "g_state.h"
#include "hu_stuff.h" // chat_on
#include "i_system.h"
#include "i_time.h" // I_GetTime
#include "k_follower.h"
#include "k_menu.h"
#include "k_profiles.h"
#include "keys.h"
#include "m_argv.h"
#include "m_cond.h"
#include "m_misc.h" // M_SaveConfig
#include "m_random.h"
#include "music.h"
#include "r_draw.h" // R_GetTranslationColormap
#include "r_skins.h"
#include "s_sound.h"
#include "sounds.h"
#include "st_stuff.h" // faceprefix
#include "v_video.h"

#define ARCADE_INI "arcade.ini"
#define ARCADE_DAT "arcade.dat"

#define ARCADE_MAXKEYS 8
#define ARCADE_MAXCODE 32
#define ARCADE_MAXCREDITS 99
#define ARCADE_MAXLEVEL 83
#define ARCADE_OWNEDLEN 4096
#define ARCADE_XP_COIN 50 // a coin or credit (spec, 5.2)

// The session's timers (spec, 2).
#define ARCADE_CHARSTIME (60*TICRATE)
#define ARCADE_LANTIME (30*TICRATE)
#define ARCADE_MODETIME (20*TICRATE)
#define ARCADE_COURSETIME (30*TICRATE)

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
	STAGE_COURSE, // the game's cup, course and time attack screens
} arcadestage_t;

typedef enum
{
	SERVICE_MODE,
	SERVICE_COINS,
	SERVICE_CLEAR,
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

static struct
{
	boolean active;

	// arcade.ini
	boolean freeplay;
	UINT8 coinspercredit;
	arcadekeys_t start, coin, test;
	char code[ARCADE_MAXCODE+1];

	// arcade.dat
	UINT32 xp;
	UINT8 credits;
	UINT8 coins;
	char owned[NUMOWNED][ARCADE_OWNEDLEN]; // lowercase, separated by commas

	arcadephase_t phase;

	// The session's screens.
	arcadestage_t stage;
	tic_t stageleft;
	UINT8 modepos[MAXSPLITSCREENPLAYERS];
	boolean modevoted[MAXSPLITSCREENPLAYERS];

	// The service screen.
	UINT8 serviceitem;

	// A press of Start or Test on the title or during an attract demo, acted
	// on by the title's ticker.
	boolean pendingstart;
	boolean pendingtest;
	INT32 pendingdevice;
} arcade;

// The machine's levels: each State's last level and what a level in it costs
// (Arcade Edition spec, 5.3). Level 0 is State 0; 91 500 XP reach level 83.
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

static UINT32 K_ArcadeLevelCost(UINT8 level)
{
	size_t i;

	for (i = 0; i < NUMARCADESTATES; i++)
	{
		if (level <= arcade_states[i].last)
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
		if (level <= arcade_states[i].last)
			return (UINT8)(i + 1);
	}

	return (UINT8)NUMARCADESTATES;
}

void K_ArcadeLevelForXP(UINT32 xp, UINT8 *level, UINT8 *state, UINT32 *into, UINT32 *cost)
{
	UINT8 lvl = 0;
	UINT32 left = xp;

	while (lvl < ARCADE_MAXLEVEL)
	{
		const UINT32 next = K_ArcadeLevelCost(lvl + 1);

		if (left < next)
			break;

		left -= next;
		lvl++;
	}

	*level = lvl;
	*state = K_ArcadeStateOfLevel(lvl);
	*into = (lvl < ARCADE_MAXLEVEL) ? left : 0;
	*cost = (lvl < ARCADE_MAXLEVEL) ? K_ArcadeLevelCost(lvl + 1) : 0;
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
	else if (!strcmp(k, "coins_per_credit"))
	{
		const INT32 n = atoi(value);
		if (n >= 1 && n <= 9)
			arcade.coinspercredit = (UINT8)n;
		else
			CONS_Alert(CONS_WARNING, "arcade.ini: coins_per_credit is 1 to 9, not \"%s\"\n", value);
	}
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
		"coins = %u\n",
		(unsigned)arcade.xp, (unsigned)arcade.credits, (unsigned)arcade.coins);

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
static void K_ArcadeApplyUnlocks(void)
{
	UINT16 i;

	if (gamedata == NULL)
		return;

	for (i = 0; i < MAXUNLOCKABLES; i++)
	{
		gamedata->unlocked[i] = K_ArcadeOwnsUnlockable(&unlockables[i]);
		gamedata->unlockpending[i] = false;
	}

	// No first boot.
	gamedata->gonerlevel = GDGONER_DONE;
}

//
// The mode
//

static void K_ArcadeToTitle(void)
{
	arcade.phase = ARCADE_TITLE;
	arcade.stage = STAGE_NONE;
	arcade.pendingstart = arcade.pendingtest = false;
}

static void K_ArcadeTurnOn(void)
{
	arcade.active = true;
	K_ArcadeToTitle();
	K_ArcadeWriteDefaultIni();
	K_ArcadeApplyUnlocks();
	CONS_Printf("Arcade mode on\n");
}

void K_ArcadeInit(void)
{
	memset(&arcade, 0, sizeof arcade);

	arcade.freeplay = true;
	arcade.coinspercredit = 1;
	K_ArcadeParseKeys("start_keys", ARCADE_DEFAULT_START, &arcade.start);
	K_ArcadeParseKeys("coin_keys", ARCADE_DEFAULT_COIN, &arcade.coin);
	K_ArcadeParseKeys("test_keys", ARCADE_DEFAULT_TEST, &arcade.test);
	strlcpy(arcade.code, ARCADE_DEFAULT_CODE, sizeof arcade.code);
	// The owned lists start empty: State 0 is owned without them
	// (K_ArcadeOwns), they hold what the levels win.

	// Read even with the mode off: its code turns it on.
	K_ArcadeReadPairs(ARCADE_INI, K_ArcadeApplyIni);
	K_ArcadeReadPairs(ARCADE_DAT, K_ArcadeApplyDat);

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

static void K_ArcadeCoin(void)
{
	S_StartSound(NULL, sfx_itemup);

	if (arcade.freeplay)
		return;

	if (++arcade.coins >= arcade.coinspercredit)
	{
		arcade.coins = 0;
		if (arcade.credits < ARCADE_MAXCREDITS)
			arcade.credits++;
	}

	arcade.xp += ARCADE_XP_COIN;
	K_ArcadeSaveDat();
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

// A press on the title: its credit, then the game's character select, its
// player in on their device, as Guest. The others join there.
static void K_ArcadeStartSession(INT32 device)
{
	if (!K_ArcadePayJoin())
		return;

	arcade.phase = ARCADE_FLOW;
	arcade.stage = STAGE_NONE;

	K_ArcadeEnterMenus(&PLAY_CharSelectDef);
	M_CharacterSelectSeat(0, device);
}

//
// The vote on the mode (spec, 2)
//

static boolean K_ArcadeModeInput(INT32 ch);
static void K_ArcadeDrawModeVote(void);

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

static void K_ArcadeOpenModeVote(void)
{
	UINT8 n = 0;

	// Alone: Grand Prix, Time Trial, Match Race. Together: Grand Prix,
	// Match Race, Battle. (More than four, over the LAN: Match Race, Battle.)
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

	arcade_nummodes = n;
	ARCADE_ModeMenu[n++] = arcade_modeend;

	ARCADE_ModeDef.numitems = n;
	ARCADE_ModeDef.lastOn = 0;
	memset(arcade.modepos, 0, sizeof arcade.modepos);
	memset(arcade.modevoted, 0, sizeof arcade.modevoted);

	M_SetupNextMenu(&ARCADE_ModeDef, false);
}

// The rules every mode plays by (spec, 3): Gear 2, no Encore.
static void K_ArcadeSetRules(void)
{
	CV_StealthSetValue(&cv_dummygpdifficulty, KARTSPEED_NORMAL);
	CV_StealthSetValue(&cv_dummykartspeed, KARTSPEED_NORMAL);
	CV_StealthSetValue(&cv_dummygpencore, 0);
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
	ARCADE_ModeMenu[winner].itemaction.routine(0);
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
	}

	// The game's drawer shows the first player's cursor.
	itemOn = arcade.modepos[0];

	// Everyone has voted: no more waiting, the ticker counts the votes.
	if (allvoted)
		arcade.stageleft = 0;

	return true;
}

static void K_ArcadeDrawModeVote(void)
{
	const UINT8 n = arcade_nummodes;
	UINT8 i;

	M_DrawKartGamemodeMenu();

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

// Start, or a confirm, from a player at this cabinet: no more waiting. Not
// in the screen's first second, so that the presses that ended the
// characters do not skip it.
static void K_ArcadeLanGo(void)
{
	if (arcade.stage != STAGE_LAN || ARCADE_LANTIME - arcade.stageleft < TICRATE)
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

	// The call itself (spec, 2) is the next piece: the cabinets found, each
	// one's players, up to MAXPLAYERS in all.
	V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 32, V_GRAYMAP,
		va("PLAYERS: %u / %u", (unsigned)setup_numplayers, (unsigned)MAXPLAYERS));
	V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 22, V_GRAYMAP, "LAN: NOT WIRED YET");

	if (K_ArcadeBlinkOn())
		V_DrawCenteredThinString(BASEVIDWIDTH/2, y + boxh - 12, V_YELLOWMAP, "PRESS START TO GO");
}

static void K_ArcadeOpenLanWait(void)
{
	ARCADE_LanDef.lastOn = 0;
	M_SetupNextMenu(&ARCADE_LanDef, false);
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

	K_ArcadeOpenLanWait();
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
	if (m == &PLAY_CupSelectDef || m == &PLAY_LevelSelectDef || m == &PLAY_TimeAttackDef)
		return STAGE_COURSE;
	return STAGE_NONE;
}

static tic_t K_ArcadeStageTime(arcadestage_t stage)
{
	switch (stage)
	{
		case STAGE_CHARS: return ARCADE_CHARSTIME;
		case STAGE_LAN: return ARCADE_LANTIME;
		case STAGE_MODE: return ARCADE_MODETIME;
		case STAGE_COURSE: return ARCADE_COURSETIME;
		default: return 0;
	}
}

void K_ArcadeMenuTicker(void)
{
	arcadestage_t stage;

	if (!arcade.active || arcade.phase != ARCADE_FLOW || !menuactive)
		return;

	// Not while a screen gives way to the next, nor over a message.
	if (menutransition.tics != 0 || menutransition.dest != 0 || menumessage.active)
		return;

	stage = K_ArcadeStageOf(currentMenu);
	if (stage == STAGE_NONE)
		return;

	// A new stage starts its timer. The cup, the course and the time attack
	// screen are one stage, one timer.
	if (stage != arcade.stage)
	{
		arcade.stage = stage;
		arcade.stageleft = K_ArcadeStageTime(stage);
	}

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
			K_ArcadeOpenModeVote();
			arcade.stageleft = TICRATE;
			break;

		case STAGE_MODE:
			// Once; again a second later if the mode's screen is still there.
			K_ArcadeModeResolve();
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
	K_ArcadeCoin();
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

		// On the attract, in coin mode, any button goes on once there is a
		// credit (Gibax, 2026-12-10); in free play, Start.
		const boolean start = K_ArcadeHasKey(&arcade.start, keynum)
			|| (!arcade.freeplay && arcade.credits > 0 && !test && K_ArcadeIsButton(keynum));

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
}

static void K_ArcadeDrawCredits(void)
{
	const INT32 f = V_SNAPTOBOTTOM|V_SNAPTORIGHT;
	// Above the game's frame counter (showfps), which takes the bottom right
	// corner: in the first test it hid FREE PLAY.
	const INT32 x = BASEVIDWIDTH - 8, y = BASEVIDHEIGHT - 26;

	if (arcade.freeplay)
		V_DrawRightAlignedThinString(x, y, f, "FREE PLAY");
	else if (arcade.coins > 0)
		V_DrawRightAlignedThinString(x, y, f,
			va("CREDIT %u  %u/%u", (unsigned)arcade.credits, (unsigned)arcade.coins, (unsigned)arcade.coinspercredit));
	else
		V_DrawRightAlignedThinString(x, y, f, va("CREDIT %u", (unsigned)arcade.credits));
}

static void K_ArcadeDrawPressStart(void)
{
	if (K_ArcadeBlinkOn())
	{
		V_DrawCenteredMenuString(BASEVIDWIDTH/2, BASEVIDHEIGHT - 40, V_SNAPTOBOTTOM,
			arcade.freeplay ? "PRESS START"
			: (arcade.credits > 0) ? "PRESS ANY BUTTON" : "INSERT COIN");
	}
}

static void K_ArcadeDrawService(void)
{
	const INT32 boxw = 220, boxh = 120;
	const INT32 x = (BASEVIDWIDTH - boxw)/2, y = 40;
	UINT8 i;

	V_DrawFill(x, y, boxw, boxh, 159);
	V_DrawCenteredMenuString(BASEVIDWIDTH/2, y + 6, V_YELLOWMAP, "SERVICE");

	for (i = 0; i < NUMSERVICEITEMS; i++)
	{
		const INT32 ly = y + 28 + i*14;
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

void K_ArcadeDrawer(void)
{
	boolean title, attract;

	if (!arcade.active)
		return;

	// The session's screens: their timer, top right.
	if (menuactive)
	{
		if (arcade.phase == ARCADE_FLOW && arcade.stage != STAGE_NONE
			&& K_ArcadeStageOf(currentMenu) == arcade.stage)
		{
			V_DrawRightAlignedMenuString(BASEVIDWIDTH - 8, 6, V_SNAPTOTOP|V_SNAPTORIGHT|V_YELLOWMAP,
				va("%u", (unsigned)((arcade.stageleft + TICRATE - 1) / TICRATE)));
		}

		// The credits, while the players join.
		if (arcade.phase == ARCADE_FLOW && arcade.stage == STAGE_CHARS
			&& currentMenu == &PLAY_CharSelectDef)
			K_ArcadeDrawCredits();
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
	else
		K_ArcadeDrawPressStart();

	K_ArcadeDrawCredits();
}
