// DR. ROBOTNIK'S RING RACERS
//-----------------------------------------------------------------------------
// Copyright (C) 2025 by Kart Krew.
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------
/// \file  byteptr_bounded.h
/// \brief byteptr.h's WRITE macros, bounded, for the game state archive
///
/// The archive (P_SaveNetGame and what it calls) writes through byteptr.h's
/// macros, which never look at the end of the buffer: a state bigger than the
/// buffer ran past it, and SV_SendSaveGame only measured the length after the
/// fact. A Lua addon holding 720 KiB in NetVars took a host down that way the
/// moment a player joined (WORLDWIDE.md 9.39).
///
/// These write only when the bytes fit under g_savelimit, and move the pointer
/// on either way: past the end they count instead of writing, so the caller
/// still learns the size the archive needed, and can refuse it. Below the
/// limit they write exactly the bytes byteptr.h writes.
///
/// The bound is on the address written to, not on the cursor, so a count
/// written back through a pointer taken earlier (p_saveg.cpp's countat,
/// CV_SaveVars's count_p) is held to it as well. Multi-byte writes and
/// WRITEMEM are all or nothing; strings go byte by byte through WRITECHAR.
///
/// Two ways to use it:
/// - SAVE_WRITE* by name (archive_wrapper.hpp, CV_SaveVars), where the rest
///   of the file writes into other buffers;
/// - #define SAVE_BOUND_WRITES before including it, as the last include of a
///   file that writes into nothing but the archive (p_saveg.cpp,
///   lua_script.c): byteptr.h's WRITE* then become these.
///
/// With g_savelimit NULL -- outside an archive -- nothing is bounded, as before.

#ifndef __BYTEPTR_BOUNDED_H__
#define __BYTEPTR_BOUNDED_H__

#include "doomtype.h"
#include "byteptr.h"

#ifdef __cplusplus
extern "C" {
#endif

// One past the last byte the archive being written may touch: the end of its
// savebuffer_t while P_SaveNetGame, P_SaveGame or P_ArchiveMobjForDiagnostics
// runs (p_saveg.cpp), NULL otherwise.
extern UINT8 *g_savelimit;

#ifdef __cplusplus
} // extern "C"
#endif

#define SAVEW_ROOM(p, n) \
	(g_savelimit == NULL || (uintptr_t)(p) + (size_t)(n) <= (uintptr_t)g_savelimit)

#define SAVEW_ADVANCE(p, n) \
	(*(void **)(&(p)) = (void *)((UINT8 *)(p) + (n)))

#ifndef SRB2_BIG_ENDIAN
#define SAVEW_PUT(p, v, n) memcpy((void *)(p), &(v), (n))
#else
#define SAVEW_PUT(p, v, n) do { \
	if ((n) == 1) \
		*(UINT8 *)(p) = (UINT8)(v); \
	else if ((n) == 2) \
		writeshort((void *)(p), (INT32)(v)); \
	else \
		writelong((void *)(p), (INT32)(v)); \
} while (0)
#endif

// The value is taken whether or not it is written, as byteptr.h takes it.
#define SAVEW_TYPED(T, p, b) do { \
	const T savew_v = (T)(b); \
	if (SAVEW_ROOM(p, sizeof (T))) \
		SAVEW_PUT(p, savew_v, sizeof (T)); \
	SAVEW_ADVANCE(p, sizeof (T)); \
} while (0)

#define SAVE_WRITEUINT8(p,b)  SAVEW_TYPED(UINT8, p, b)
#define SAVE_WRITESINT8(p,b)  SAVEW_TYPED(SINT8, p, b)
#define SAVE_WRITEINT16(p,b)  SAVEW_TYPED(INT16, p, b)
#define SAVE_WRITEUINT16(p,b) SAVEW_TYPED(UINT16, p, b)
#define SAVE_WRITEINT32(p,b)  SAVEW_TYPED(INT32, p, b)
#define SAVE_WRITEUINT32(p,b) SAVEW_TYPED(UINT32, p, b)
#define SAVE_WRITECHAR(p,b)   SAVEW_TYPED(char, p, b)
#define SAVE_WRITEFIXED(p,b)  SAVEW_TYPED(fixed_t, p, b)
#define SAVE_WRITEANGLE(p,b)  SAVEW_TYPED(angle_t, p, b)

// All or nothing: a copy that would cross the limit is not started.
#define SAVE_WRITEMEM(p, s, n) do { \
	const size_t savew_n = (n); \
	if (SAVEW_ROOM(p, savew_n)) \
		memcpy((void *)(p), (s), savew_n); \
	SAVEW_ADVANCE(p, savew_n); \
} while (0)

#define SAVE_WRITESTRING(p, s) do { \
	size_t savew_i; \
	for (savew_i = 0; (s)[savew_i] != '\0'; savew_i++) \
		SAVE_WRITECHAR(p, (s)[savew_i]); \
	SAVE_WRITECHAR(p, '\0'); \
} while (0)

#ifdef SAVE_BOUND_WRITES
#undef WRITEUINT8
#undef WRITESINT8
#undef WRITEINT16
#undef WRITEUINT16
#undef WRITEINT32
#undef WRITEUINT32
#undef WRITECHAR
#undef WRITEFIXED
#undef WRITEANGLE
#undef WRITEMEM

#define WRITEUINT8(p,b)  SAVE_WRITEUINT8(p,b)
#define WRITESINT8(p,b)  SAVE_WRITESINT8(p,b)
#define WRITEINT16(p,b)  SAVE_WRITEINT16(p,b)
#define WRITEUINT16(p,b) SAVE_WRITEUINT16(p,b)
#define WRITEINT32(p,b)  SAVE_WRITEINT32(p,b)
#define WRITEUINT32(p,b) SAVE_WRITEUINT32(p,b)
#define WRITECHAR(p,b)   SAVE_WRITECHAR(p,b)
#define WRITEFIXED(p,b)  SAVE_WRITEFIXED(p,b)
#define WRITEANGLE(p,b)  SAVE_WRITEANGLE(p,b)
#define WRITEMEM(p,s,n)  SAVE_WRITEMEM(p,s,n)
// WRITESTRING, WRITESTRINGN and WRITESTRINGL write through WRITECHAR, which
// a macro looks up where it is used: they are bounded too.
#endif

#endif // __BYTEPTR_BOUNDED_H__
