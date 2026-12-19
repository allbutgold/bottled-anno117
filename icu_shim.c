// Minimal icu.dll for Wine/CrossOver: time zones only.
//
// Windows 10 and later ship icu.dll in system32. Microsoft's C++ runtime loads it for std::chrono
// time zones and throws an exception when it is missing. Wine 10 (CrossOver 25) has no icu.dll,
// so Ubisoft Connect crashes while it reads achievement timestamps, just before it starts a game.
//
// This DLL provides the functions that runtime loads (see microsoft/STL, stl/src/tzdb.cpp) and nothing
// else. The data comes from macOS's own time zone files (TZif, RFC 9636), read through Wine's
// \\?\unix path. If they can't be read, it offers only UTC, which still keeps programs from crashing.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define EXPORT __cdecl                 // calling convention of every ICU function on Windows
#define ZONEINFO L"\\\\?\\unix\\usr\\share\\zoneinfo\\"
#define MAX_ID 64
#define MAX_FILE (1 << 20)

// Read by the scripts to tell this DLL from a real icu.dll.
__attribute__((used)) static const char MARKER[] = "anno_icu_shim";

typedef int32_t UErrorCode;            // > 0 is a failure, < 0 a warning
enum { U_STRING_NOT_TERMINATED_WARNING = -124, U_ILLEGAL_ARGUMENT_ERROR = 1, U_MEMORY_ALLOCATION_ERROR = 7,
       U_BUFFER_OVERFLOW_ERROR = 15, U_UNSUPPORTED_ERROR = 16 };
enum { UCAL_ZONE_OFFSET = 15, UCAL_DST_OFFSET = 16 };
enum { TRANSITION_NEXT, TRANSITION_NEXT_INCLUSIVE, TRANSITION_PREVIOUS, TRANSITION_PREVIOUS_INCLUSIVE };
#define FAILED_(s) (!(s) || *(s) > 0)

typedef struct { int32_t off, save; char abbr[12]; } Period;   // seconds; off includes save

typedef struct Zone {
  struct Zone *next;
  WCHAR id[MAX_ID];
  int count;          // number of transitions
  int64_t *at;        // at[i]: Unix time when periods[i + 1] starts
  Period *periods;    // count + 1 entries; periods[0] applies before the first transition
} Zone;

typedef struct { const Zone *zone; int64_t sec; } UCalendar;
typedef struct { int pos; } UEnumeration;

static CRITICAL_SECTION g_lock;        // guards g_zones
static Zone *g_zones;
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static WCHAR (*g_ids)[MAX_ID];         // sorted, unique
static int g_id_count;
static WCHAR g_local[MAX_ID] = L"Etc/UTC";
static char g_version[16] = "2026a";

static const WCHAR FALLBACK_IDS[][MAX_ID] = { L"Etc/GMT", L"Etc/UTC", L"GMT", L"UTC" };
#define FALLBACK_COUNT ((int)(sizeof FALLBACK_IDS / sizeof *FALLBACK_IDS))

// ---------------------------------------------------------------- files

static BYTE *read_unix_file(const WCHAR *path, DWORD *size) {
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return NULL;
  LARGE_INTEGER len;
  BYTE *buf = NULL;
  DWORD got = 0;
  if (GetFileSizeEx(f, &len) && len.QuadPart > 0 && len.QuadPart <= MAX_FILE && (buf = malloc((size_t)len.QuadPart + 1))) {
    if (ReadFile(f, buf, (DWORD)len.QuadPart, &got, NULL) && got == (DWORD)len.QuadPart) {
      buf[got] = 0;
      *size = got;
    } else {
      free(buf);
      buf = NULL;
    }
  }
  CloseHandle(f);
  return buf;
}

// Zone names become part of a path, so accept only the characters real names use (no dots).
static BOOL valid_id(const WCHAR *id) {
  if (!*id || *id == '/') return FALSE;
  for (; *id; id++)
    if (!((*id >= 'A' && *id <= 'Z') || (*id >= 'a' && *id <= 'z') || (*id >= '0' && *id <= '9') || *id == '/' ||
          *id == '_' || *id == '-' || *id == '+'))
      return FALSE;
  return TRUE;
}

static BYTE *read_zone_file(const WCHAR *id, DWORD *size) {
  WCHAR path[MAX_ID + 48] = ZONEINFO;
  if (!valid_id(id)) return NULL;
  wcscat(path, id);
  for (WCHAR *p = path; *p; p++)
    if (*p == '/') *p = '\\';
  return read_unix_file(path, size);
}

// ---------------------------------------------------------------- TZif

static uint32_t be32(const BYTE *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static int64_t be64(const BYTE *p) { return (int64_t)((uint64_t)be32(p) << 32 | be32(p + 4)); }

typedef struct { uint32_t isut, isstd, leap, times, types, chars; } Header;

// Checks one TZif header and returns the size of the data block after it, or -1.
static int64_t read_header(const BYTE *p, int64_t left, int time_size, Header *h) {
  if (left < 44 || memcmp(p, "TZif", 4)) return -1;
  h->isut = be32(p + 20); h->isstd = be32(p + 24); h->leap = be32(p + 28);
  h->times = be32(p + 32); h->types = be32(p + 36); h->chars = be32(p + 40);
  if (h->isut > 256 || h->isstd > 256 || h->leap > 10000 || h->times > 100000 || !h->types || h->types > 256 || h->chars > 65536)
    return -1;
  int64_t n = (int64_t)h->times * (time_size + 1) + h->types * 6 + h->chars + (int64_t)h->leap * (time_size + 4) + h->isstd + h->isut;
  return n <= left - 44 ? n : -1;
}

static BOOL parse_tzif(Zone *z, const BYTE *d, DWORD size) {
  Header h;
  int64_t n = read_header(d, size, 4, &h);
  if (n < 0 || d[4] < '2') return FALSE;                          // version 1 has no 64-bit data
  const BYTE *p = d + 44 + n;
  if (read_header(p, size - (p - d), 8, &h) < 0) return FALSE;
  const BYTE *times = p + 44, *index = times + h.times * 8, *types = index + h.times, *chars = types + h.types * 6;

  z->at = malloc((h.times + 1) * sizeof *z->at);
  z->periods = calloc(h.times + 1, sizeof *z->periods);
  if (!z->at || !z->periods) return FALSE;
  z->count = (int)h.times;

  int32_t std_off = 0;
  BOOL have_std = FALSE;
  for (uint32_t i = 0; i <= h.times; i++) {
    uint32_t t = i ? index[i - 1] : 0;
    if (t >= h.types) return FALSE;
    const BYTE *type = types + t * 6;
    Period *q = &z->periods[i];
    q->off = (int32_t)be32(type);
    if (!type[4]) {
      std_off = q->off;
      have_std = TRUE;
    } else {
      q->save = have_std && q->off != std_off ? q->off - std_off : 3600;
    }
    for (uint32_t c = type[5], k = 0; c < h.chars && chars[c] && k < sizeof q->abbr - 1; c++, k++) q->abbr[k] = (char)chars[c];
    if (i) {
      z->at[i - 1] = be64(times + (i - 1) * 8);
      if (i > 1 && z->at[i - 1] <= z->at[i - 2]) return FALSE;    // must be in ascending order
    }
  }
  return TRUE;
}

static void free_zone(Zone *z) { if (z) { free(z->at); free(z->periods); free(z); } }

// Returns a cached zone, loading it on first use. Names that don't exist behave like UTC, as in ICU.
static const Zone *get_zone(const WCHAR *id) {
  EnterCriticalSection(&g_lock);
  Zone *z;
  for (z = g_zones; z; z = z->next)
    if (!wcscmp(z->id, id)) break;
  if (!z && (z = calloc(1, sizeof *z))) {
    lstrcpynW(z->id, id, MAX_ID);
    DWORD size;
    BYTE *d = read_zone_file(id, &size);
    if (!d || !parse_tzif(z, d, size)) {
      free(z->at); free(z->periods);
      z->at = NULL; z->count = 0;
      if ((z->periods = calloc(1, sizeof *z->periods))) strcpy(z->periods[0].abbr, "UTC");
    }
    free(d);
    if (z->periods) { z->next = g_zones; g_zones = z; }
    else { free_zone(z); z = NULL; }
  }
  LeaveCriticalSection(&g_lock);
  return z;
}

// Number of transitions at or before `sec`; also the index of the period in effect.
static int period_at(const Zone *z, int64_t sec) {
  int lo = 0, hi = z->count;
  while (lo < hi) {
    int mid = lo + (hi - lo) / 2;
    if (z->at[mid] <= sec) lo = mid + 1; else hi = mid;
  }
  return lo;
}

// ---------------------------------------------------------------- list of zones

static int __cdecl compare_ids(const void *a, const void *b) { return wcscmp(a, b); }

// zone.tab lines: country code, coordinates, zone name, optional comment (tab separated)
static void load_ids(void) {
  DWORD size;
  BYTE *tab = read_unix_file(ZONEINFO L"zone.tab", &size);
  int max = FALLBACK_COUNT;
  if (tab) for (DWORD i = 0; i < size; i++) max += tab[i] == '\n';
  if (!(g_ids = calloc(max + 1, sizeof *g_ids))) { free(tab); return; }
  memcpy(g_ids, FALLBACK_IDS, sizeof FALLBACK_IDS);
  int n = FALLBACK_COUNT;

  DWORD local_size = 0;
  BYTE *local = read_unix_file(L"\\\\?\\unix\\etc\\localtime", &local_size);
  for (char *line = (char *)tab, *end; line && *line && n <= max; line = end ? end + 1 : NULL) {
    if ((end = strchr(line, '\n'))) *end = 0;
    char *name = *line == '#' ? NULL : strchr(line, '\t');
    if (!name || !(name = strchr(name + 1, '\t'))) continue;
    size_t len = strcspn(++name, "\t\r");
    if (!len || len >= MAX_ID) continue;
    WCHAR *id = g_ids[n];
    for (size_t i = 0; i < len; i++) id[i] = (BYTE)name[i];
    id[len] = 0;
    DWORD zone_size;
    BYTE *zone = read_zone_file(id, &zone_size);
    if (!zone) { memset(id, 0, sizeof *g_ids); continue; }
    n++;
    // The Mac's zone is the first one whose file is identical to /etc/localtime.
    if (local && zone_size == local_size && !memcmp(zone, local, local_size)) {
      wcscpy(g_local, id);
      free(local);
      local = NULL;
    }
    free(zone);
  }
  free(local);
  free(tab);

  qsort(g_ids, n, sizeof *g_ids, compare_ids);
  g_id_count = 0;
  for (int i = 0; i < n; i++)
    if (!g_id_count || wcscmp(g_ids[g_id_count - 1], g_ids[i])) memmove(g_ids[g_id_count++], g_ids[i], sizeof *g_ids);
}

static BOOL CALLBACK init(INIT_ONCE *once, void *param, void **context) {
  (void)once; (void)param; (void)context;
  load_ids();
  DWORD size;
  BYTE *v = read_unix_file(ZONEINFO L"+VERSION", &size);
  if (v) {
    v[strcspn((char *)v, "\r\n")] = 0;
    if (*v && strlen((char *)v) < sizeof g_version) strcpy(g_version, (char *)v);
    free(v);
  }
  return TRUE;
}
static void ensure_init(void) { InitOnceExecuteOnce(&g_once, init, NULL, NULL); }

// ICU's rule for string results: return the full length, and report when the buffer is too small.
static int32_t put_string(const WCHAR *s, WCHAR *out, int32_t capacity, UErrorCode *status) {
  int32_t len = (int32_t)wcslen(s);
  if (capacity < 0 || (capacity && !out)) { *status = U_ILLEGAL_ARGUMENT_ERROR; return 0; }
  if (len > capacity) { *status = U_BUFFER_OVERFLOW_ERROR; return len; }
  if (len) memcpy(out, s, len * sizeof *s);
  if (len < capacity) out[len] = 0; else *status = U_STRING_NOT_TERMINATED_WARNING;
  return len;
}

static BOOL copy_id(WCHAR *to, const WCHAR *from, int32_t len) {
  size_t n = len < 0 ? wcslen(from) : (size_t)len;
  if (n >= MAX_ID) return FALSE;
  memcpy(to, from, n * sizeof *to);
  to[n] = 0;
  return TRUE;
}

// ---------------------------------------------------------------- exported functions

const char *EXPORT ucal_getTZDataVersion(UErrorCode *status) {
  if (FAILED_(status)) return NULL;
  ensure_init();
  return g_version;
}

UEnumeration *EXPORT ucal_openTimeZoneIDEnumeration(int type, const char *region, const int32_t *raw_offset, UErrorCode *status) {
  (void)type;
  if (FAILED_(status)) return NULL;
  if (region || raw_offset) { *status = U_UNSUPPORTED_ERROR; return NULL; }
  ensure_init();
  UEnumeration *e = calloc(1, sizeof *e);
  if (!e || !g_id_count) { free(e); *status = U_MEMORY_ALLOCATION_ERROR; return NULL; }
  return e;
}

void EXPORT uenum_close(UEnumeration *e) { free(e); }

int32_t EXPORT uenum_count(UEnumeration *e, UErrorCode *status) { return FAILED_(status) || !e ? -1 : g_id_count; }

const WCHAR *EXPORT uenum_unext(UEnumeration *e, int32_t *len, UErrorCode *status) {
  if (FAILED_(status) || !e || e->pos >= g_id_count) return NULL;
  const WCHAR *id = g_ids[e->pos++];
  if (len) *len = (int32_t)wcslen(id);
  return id;
}

int32_t EXPORT ucal_getCanonicalTimeZoneID(const WCHAR *id, int32_t len, WCHAR *out, int32_t capacity, int8_t *is_system, UErrorCode *status) {
  WCHAR name[MAX_ID];
  if (is_system) *is_system = 0;
  if (FAILED_(status)) return 0;
  if (!id || !copy_id(name, id, len) || !valid_id(name)) { *status = U_ILLEGAL_ARGUMENT_ERROR; return 0; }
  if (is_system) *is_system = 1;
  if (!wcscmp(name, L"UTC")) return put_string(L"Etc/UTC", out, capacity, status);
  if (!wcscmp(name, L"GMT")) return put_string(L"Etc/GMT", out, capacity, status);
  return put_string(name, out, capacity, status);
}

int32_t EXPORT ucal_getDefaultTimeZone(WCHAR *out, int32_t capacity, UErrorCode *status) {
  if (FAILED_(status)) return 0;
  ensure_init();
  return put_string(g_local, out, capacity, status);
}

UCalendar *EXPORT ucal_open(const WCHAR *id, int32_t len, const char *locale, int type, UErrorCode *status) {
  (void)locale; (void)type;
  WCHAR name[MAX_ID];
  if (FAILED_(status)) return NULL;
  ensure_init();
  if (!copy_id(name, id ? id : g_local, id ? len : -1)) { *status = U_ILLEGAL_ARGUMENT_ERROR; return NULL; }
  UCalendar *c = calloc(1, sizeof *c);
  if (!c || !(c->zone = get_zone(name))) { free(c); *status = U_MEMORY_ALLOCATION_ERROR; return NULL; }
  FILETIME now;
  GetSystemTimeAsFileTime(&now);
  c->sec = (int64_t)(((uint64_t)now.dwHighDateTime << 32 | now.dwLowDateTime) / 10000000) - 11644473600LL;
  return c;
}

void EXPORT ucal_close(UCalendar *c) { free(c); }

void EXPORT ucal_setMillis(UCalendar *c, double ms, UErrorCode *status) {
  if (FAILED_(status)) return;
  if (!c || ms != ms) { *status = U_ILLEGAL_ARGUMENT_ERROR; return; }
  if (ms > 8.64e15) ms = 8.64e15; else if (ms < -8.64e15) ms = -8.64e15;
  int64_t m = (int64_t)ms;
  c->sec = m / 1000 - (m % 1000 < 0);                             // round down, also before 1970
}

int32_t EXPORT ucal_get(const UCalendar *c, int field, UErrorCode *status) {
  if (FAILED_(status)) return 0;
  if (!c) { *status = U_ILLEGAL_ARGUMENT_ERROR; return 0; }
  const Period *p = &c->zone->periods[period_at(c->zone, c->sec)];
  if (field == UCAL_DST_OFFSET) return p->save * 1000;
  if (field == UCAL_ZONE_OFFSET) return (p->off - p->save) * 1000;
  *status = U_UNSUPPORTED_ERROR;
  return 0;
}

int8_t EXPORT ucal_inDaylightTime(const UCalendar *c, UErrorCode *status) { return ucal_get(c, UCAL_DST_OFFSET, status) != 0; }

int8_t EXPORT ucal_getTimeZoneTransitionDate(const UCalendar *c, int type, double *date, UErrorCode *status) {
  if (FAILED_(status)) return 0;
  if (!c || !date || type < TRANSITION_NEXT || type > TRANSITION_PREVIOUS_INCLUSIVE) { *status = U_ILLEGAL_ARGUMENT_ERROR; return 0; }
  const Zone *z = c->zone;
  int next = period_at(z, c->sec);                                // first transition after the time
  BOOL exact = next > 0 && z->at[next - 1] == c->sec;
  int i = type == TRANSITION_NEXT ? next : type == TRANSITION_NEXT_INCLUSIVE ? next - exact
        : type == TRANSITION_PREVIOUS ? next - 1 - exact : next - 1;
  if (i < 0 || i >= z->count) return 0;
  *date = (double)z->at[i] * 1000;
  return 1;
}

// Returns the abbreviation in use at the calendar's time (CET, EDT, +03), whichever name type is asked for.
int32_t EXPORT ucal_getTimeZoneDisplayName(const UCalendar *c, int type, const char *locale, WCHAR *out, int32_t capacity, UErrorCode *status) {
  (void)type; (void)locale;
  if (FAILED_(status)) return 0;
  if (!c) { *status = U_ILLEGAL_ARGUMENT_ERROR; return 0; }
  WCHAR name[sizeof(((Period *)0)->abbr)];
  const char *a = c->zone->periods[period_at(c->zone, c->sec)].abbr;
  int i = 0;
  do name[i] = (BYTE)a[i]; while (a[i++]);
  return put_string(name, out, capacity, status);
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, void *reserved) {
  (void)reserved;
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(self);
    InitializeCriticalSection(&g_lock);
  }
  return TRUE;
}
