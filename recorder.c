/* AppRecipes.Recorder.asi 1.3.1: writes down what GTA San Andreas 1.0 US does, one line for each second and one for each event, so that a
 * question about the last minutes can be answered without another start of the game.
 *
 * Next to this add-on:
 *     recorder.csv     one line for each second. The first line has the names of the columns.
 *     events.txt       icons that come and go on the map, missions, saves, long frames, places where CJ is moved, death, loading.
 *     pauses.txt       where the game was while a frame took very long: the functions on its stack, the innermost first, and
 *                      where the thread that reads models from the disk was at the same moment. When Windows is opening or
 *                      looking up a file, we also write its name.
 *                      We have to stop the game for a moment to read its stack, so we only do that when there is a file stacks.on
 *                      next to this add-on. Without it, we write only how long the frame took.
 * The files of the three games before have the numbers 1 to 3 in their names. */

#include <windows.h>
#include <math.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AT(type, address) (*(__typeof__(type) const volatile *)(uintptr_t)(address))
#define GAME_CLOCK 0xB7CB84u
#define CAMERA 0xB6F9CCu
#define PLAYER 0xB7CD98u
#define TRACES 0xBA86F0u
#define TRACE_SIZE 0x28u
#define SCRIPTS 0xA8B42Cu
#define VISIBLE_CODE 0x553522u /* in CRenderer::AddEntityToRenderList: the address of the number of visible things, after mov eax */
#define VISIBLE_OPCODE 0xA1
#define MOST_ICONS 250
#define LONG_FRAME_MS 50.0
#define MOVED 40.0f /* metres in one frame */
#define KEPT 3
#define MOST_FRAMES 1000

typedef struct { float x, y, z; } Point;
typedef struct { uint8_t *things; const uint8_t *flags; int32_t size; } Pool;

/* The parts of a frame, in their order. Each one is a call in Idle(), 0x53E920. */
enum { LOGIC, CHOOSE, SCENE, EFFECTS, FLAT, SHOW, PARTS };
static const struct { uint32_t call; const char *name; } PART[PARTS] = {{0x53E981, "logic_ms"}, {0x53E9F9, "choose_ms"}, {0x53EABF, "scene_ms"}, {0x53EAD3, "effects_ms"}, {0x53EB12, "hud_ms"}, {0x53EC01, "show_ms"}};
typedef int(__cdecl *Part)(int, int, int, int);
static Part g_part[PARTS];
static double g_part_ms[PARTS];

typedef void(__cdecl *Times)(double *out); /* from HDR Output: ms that we waited for the graphics card, ms in Present, frames, refreshes of the screen that showed them */
static char g_folder[MAX_PATH];
static HANDLE g_seconds, g_events;
static double g_frames[MOST_FRAMES];
static int g_frame_count;

static double now_ms(void) {
    static LARGE_INTEGER frequency;
    LARGE_INTEGER now;
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart * 1000 / (double)frequency.QuadPart;
}

/* ------------------------------------------------------------------------------------------------------------------------------ files */

/* Mod Loader redirects the file functions in our import table and allows no new files here, so we take them from kernel32. */
static FARPROC of_kernel(const char *name) { return GetProcAddress(GetModuleHandleA("kernel32.dll"), name); }

static HANDLE open_file(const char *name, const char *ending) {
    typedef HANDLE(WINAPI * Create)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
    typedef BOOL(WINAPI * Move)(LPCSTR, LPCSTR, DWORD);
    char from[MAX_PATH + 40], to[MAX_PATH + 40];
    for (int i = KEPT; i > 0; i--) {
        snprintf(to, sizeof to, "%s%s.%d%s", g_folder, name, i, ending);
        if (i > 1) snprintf(from, sizeof from, "%s%s.%d%s", g_folder, name, i - 1, ending);
        else snprintf(from, sizeof from, "%s%s%s", g_folder, name, ending);
        ((Move)(void *)of_kernel("MoveFileExA"))(from, to, MOVEFILE_REPLACE_EXISTING);
    }
    snprintf(from, sizeof from, "%s%s%s", g_folder, name, ending);
    return ((Create)(void *)of_kernel("CreateFileA"))(from, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

static void put(HANDLE file, const char *text, int length) {
    DWORD written;
    if (file != INVALID_HANDLE_VALUE && file) WriteFile(file, text, (DWORD)length, &written, NULL);
}

static const Point *place(const uint8_t *thing) {
    const uint8_t *matrix = *(uint8_t *const *)(thing + 0x14);
    return (const Point *)(matrix ? matrix + 0x30 : thing + 4);
}
static uint8_t *cj(void) { return AT(uint8_t *, PLAYER); }

static void event(const char *format, ...) {
    char line[400];
    SYSTEMTIME t;
    GetLocalTime(&t);
    const uint8_t *me = cj();
    const Point nowhere = {0, 0, 0}, *p = me ? place(me) : &nowhere;
    int n = snprintf(line, sizeof line, "%02d:%02d:%02d.%03d  %02d:%02d in the game, CJ at %.0f %.0f %.0f: ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, AT(uint8_t, 0xB70153), AT(uint8_t, 0xB70152), p->x, p->y, p->z);
    va_list args;
    va_start(args, format);
    n += vsnprintf(line + n, sizeof line - (size_t)n - 3, format, args);
    va_end(args);
    if (n > (int)sizeof line - 3) n = (int)sizeof line - 3;
    line[n++] = '\r';
    line[n++] = '\n';
    put(g_events, line, n);
}

/* ----------------------------------------------------------------------------------------------------------------------------- events */

static void look_at_icons(void) {
    static struct { uint8_t on, sprite; float x, y; } before[MOST_ICONS];
    static int first = 1;
    int come = 0, go = 0;
    for (int i = 0; i < MOST_ICONS; i++) {
        const uint8_t *t = (const uint8_t *)(uintptr_t)(TRACES + TRACE_SIZE * (uint32_t)i);
        uint8_t on = (t[0x25] & 2) != 0, sprite = t[0x24];
        float x = *(const float *)(const void *)(t + 8), y = *(const float *)(const void *)(t + 12);
        if (on && !(fabsf(x) < 1e5f && fabsf(y) < 1e5f)) on = 0;
        int same = on == before[i].on && (!on || (sprite == before[i].sprite && fabsf(x - before[i].x) < 1 && fabsf(y - before[i].y) < 1));
        if (!same && !first && sprite) {
            if (before[i].on && go++ < 12) event("map icon %d at %.0f %.0f is gone", before[i].sprite, before[i].x, before[i].y);
            if (on && come++ < 12) event("map icon %d at %.0f %.0f is there", sprite, x, y);
        }
        before[i].on = on; before[i].sprite = sprite; before[i].x = x; before[i].y = y;
    }
    if (go > 12 || come > 12) event("in this second %d map icons went and %d came", go, come);
    first = 0;
}

static char g_mission[9];
static void look_at_missions(void) {
    static char before[9];
    char now[9] = "";
    int steps = 0;
    for (const uint8_t *s = AT(uint8_t *, SCRIPTS); s && steps < 2000; s = *(uint8_t *const *)s, steps++)
        if (s[0xDC]) { memcpy(now, s + 8, 8); break; }
    const uint8_t *space = *(uint8_t **)(uintptr_t)0x468D5E;
    int flag = space ? *(const int32_t *)(const void *)(space + 1636) : 0;
    static int flag_before;
    if (strcmp(now, before)) {
        if (before[0]) event("the mission script %s has ended", before);
        if (now[0]) event("the mission script %s starts", now);
        strcpy(before, now);
    }
    if (flag != flag_before) event(flag ? "the game counts a mission from now on, and hides the icons of houses and missions" : "no mission any more");
    flag_before = flag;
    strcpy(g_mission, now[0] ? now : flag ? "yes" : "");
}

/* ---------------------------------------------------------------------------------------------------------------------------- seconds */

static int count(uint32_t pool_at, uint32_t size, int kind_at, int kind) {
    const Pool *pool = AT(Pool *, pool_at);
    int n = 0;
    for (int i = 0; pool && i < pool->size; i++) n += !(pool->flags[i] & 0x80) && (!size || pool->things[(uint32_t)i * size + (uint32_t)kind_at] == kind);
    return n;
}

static int smaller(const void *a, const void *b) { return (*(const double *)a > *(const double *)b) - (*(const double *)a < *(const double *)b); }

/* The number of things that the game draws. A limit adjuster moves it, so we read its address from the code. */
static int visible_things(void) {
    const uint8_t *code = (const uint8_t *)(uintptr_t)VISIBLE_CODE;
    if (code[-1] != VISIBLE_OPCODE) return -1;
    const volatile int *at = *(const volatile int *const *)(const void *)code;
    MEMORY_BASIC_INFORMATION m;
    static const volatile int *known;
    if (at != known) {
        if (!VirtualQuery((const void *)(uintptr_t)at, &m, sizeof m) || m.State != MEM_COMMIT) return -1;
        known = at;
    }
    return *at;
}

static void write_second(double seconds) {
    static double last_times[4];
    static ULONGLONG last_busy;
    double times[4] = {0};
    static Times hdr;
    if (!hdr) hdr = (Times)(void *)GetProcAddress(GetModuleHandleA("AppRecipes.HdrOutput.asi"), "AppRecipes_Times");
    if (hdr) hdr(times);
    FILETIME a, b, kernel, user;
    GetThreadTimes(GetCurrentThread(), &a, &b, &kernel, &user);
    ULONGLONG busy = (((ULONGLONG)kernel.dwHighDateTime << 32) | kernel.dwLowDateTime) + (((ULONGLONG)user.dwHighDateTime << 32) | user.dwLowDateTime);
    PROCESS_MEMORY_COUNTERS memory = {.cb = sizeof memory};
    MEMORYSTATUSEX space = {.dwLength = sizeof space};
    GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof memory);
    GlobalMemoryStatusEx(&space);
    SYSTEMTIME t;
    GetLocalTime(&t);
    const uint8_t *me = cj();
    const Point nowhere = {0, 0, 0}, *p = me ? place(me) : &nowhere;
    const float *eye = (const float *)(uintptr_t)CAMERA;
    const uint8_t *car = me && *(const uint32_t *)(const void *)(me + 0x46C) & 0x100 ? *(uint8_t *const *)(me + 0x58C) : NULL;
    int n = g_frame_count < MOST_FRAMES ? g_frame_count : MOST_FRAMES;
    double total = 0, uneven = 0;
    for (int i = 0; i < n; i++) total += g_frames[i];
    for (int i = 1; i < n; i++) uneven += fabs(g_frames[i] - g_frames[i - 1]);
    double jump = n > 1 ? uneven / (n - 1) : 0;
    qsort(g_frames, (size_t)n, sizeof *g_frames, smaller);
    char line[700];
    int k = snprintf(line, sizeof line, "%02d:%02d:%02d,%.1f,%.2f,%.2f,%.2f,%.2f,%.2f,%.0f", t.wHour, t.wMinute, t.wSecond, n / seconds, n ? total / n : 0, n ? g_frames[n / 2] : 0, n ? g_frames[n * 95 / 100] : 0, n ? g_frames[n - 1] : 0, jump,
                     last_busy ? (double)(busy - last_busy) / 1e5 / seconds : 0);
    for (int i = 0; i < PARTS; i++) k += snprintf(line + k, sizeof line - (size_t)k, ",%.2f", n ? g_part_ms[i] / n : 0);
    double shown = times[2] - last_times[2];
    k += snprintf(line + k, sizeof line - (size_t)k, ",%.2f,%.2f,%.0f,%.0f", shown > 0 ? (times[0] - last_times[0]) / shown : 0, shown > 0 ? (times[1] - last_times[1]) / shown : 0, shown, times[3] - last_times[3]);
    k += snprintf(line + k, sizeof line - (size_t)k, ",%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%d,%02d:%02d,%d,%d", p->x, p->y, p->z, eye[0], eye[1], eye[2], AT(int, 0xB72914), AT(uint8_t, 0xB70153), AT(uint8_t, 0xB70152), AT(uint8_t, 0xB7014E), AT(int16_t, 0xC81320));
    k += snprintf(line + k, sizeof line - (size_t)k, ",%d,%d,%d,%d,%d", count(0xB74490, 0x7C4, 0x484, 1), count(0xB74490, 0x7C4, 0x484, 2), count(0xB74494, 0, 0, 0), count(0xB7449C, 0, 0, 0), visible_things());
    k += snprintf(line + k, sizeof line - (size_t)k, ",%.0f,%d,%.0f,%.0f,%d,%.0f,%s\r\n", AT(uint32_t, 0x8E4CB4) / 1048576.0, AT(int, 0x8E4CB8), (double)memory.WorkingSetSize / 1048576.0, (double)space.ullAvailVirtual / 1048576.0,
                  car ? *(const int16_t *)(const void *)(car + 0x22) : 0, me ? *(const float *)(const void *)(me + 0x540) : 0, g_mission);
    put(g_seconds, line, k);
    memcpy(last_times, times, sizeof times);
    last_busy = busy;
    memset(g_part_ms, 0, sizeof g_part_ms);
    g_frame_count = 0;
}

/* ----------------------------------------------------------------------------------------------------------------------------- pauses */

#define WATCH_AFTER_MS 35 /* a frame at 60 per second takes 17 */
#define MOST_LOOKS 14
#define STACK_WORDS 3000
#define MOST_CALLS 26

#define LOADER_START 0x406560u /* the function of the thread that reads models from the disk */

#define NAME_LETTERS 260

typedef struct { uint32_t ms, at, count, stack[STACK_WORDS]; wchar_t file[NAME_LETTERS + 1]; } Look;
static Look g_looks[MOST_LOOKS], g_loader_looks[MOST_LOOKS];
static HANDLE g_pauses, g_main, g_loader;
static uint32_t g_stack_end, g_loader_stack_end;
static volatile uint32_t g_frame, g_frame_began;
static int g_read_stacks;

/* The functions of ntdll that open or look up a file, and which argument has the name. Each one stands still at the return from Windows. */
static struct { const char *name; int argument; uint32_t at; } g_file_calls[] = {{"NtCreateFile", 3, 0}, {"NtOpenFile", 3, 0}, {"NtQueryAttributesFile", 1, 0}, {"NtQueryFullAttributesFile", 1, 0}};
enum { FILE_CALLS = sizeof g_file_calls / sizeof *g_file_calls, STUB_SIZE = 16 };
typedef struct { ULONG size; HANDLE folder; const struct { USHORT bytes, most; const wchar_t *letters; } *name; } FileObject;

static int can_read(const void *at, size_t size) {
    MEMORY_BASIC_INFORMATION m;
    return at && VirtualQuery(at, &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && (const uint8_t *)at + size <= (const uint8_t *)m.BaseAddress + m.RegionSize;
}

static void copy_file_name(Look *l) {
    l->file[0] = 0;
    for (int i = 0; i < FILE_CALLS; i++) {
        if (!g_file_calls[i].at || l->at - g_file_calls[i].at >= STUB_SIZE || l->count < 5) continue;
        const FileObject *o = (const FileObject *)(uintptr_t)l->stack[g_file_calls[i].argument];
        if (!can_read(o, sizeof *o) || !can_read(o->name, sizeof *o->name)) return;
        size_t bytes = o->name->bytes, most = NAME_LETTERS * sizeof(wchar_t);
        if (bytes > most) bytes = most;
        if (!can_read(o->name->letters, bytes)) return;
        memcpy(l->file, o->name->letters, bytes);
        l->file[bytes / sizeof(wchar_t)] = 0;
        return;
    }
}

/* While the game stands still, another function must not wait for it, so we only copy here. */
static int look(Look *l, HANDLE thread, uint32_t stack_end) {
    CONTEXT c;
    memset(&c, 0, sizeof c);
    c.ContextFlags = CONTEXT_CONTROL;
    if (SuspendThread(thread) == (DWORD)-1) return 0;
    int good = GetThreadContext(thread, &c) && c.Esp < stack_end && !(c.Esp & 3);
    if (good) {
        l->at = c.Eip;
        l->count = (stack_end - c.Esp) / 4;
        if (l->count > STACK_WORDS) l->count = STACK_WORDS;
        memcpy(l->stack, (const void *)(uintptr_t)c.Esp, l->count * 4);
        copy_file_name(l);
    }
    ResumeThread(thread);
    return good;
}

/* The module of an address and the offset in it. For the game itself we write the address. returns: the address must come after a call. */
static int describe(uint32_t at, int returns, char *out, size_t size) {
    MEMORY_BASIC_INFORMATION m;
    char path[MAX_PATH];
    if (at < 0x10000 || !VirtualQuery((const void *)(uintptr_t)at, &m, sizeof m) || m.State != MEM_COMMIT || m.Type != MEM_IMAGE) return 0;
    if (!(m.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) || m.Protect & PAGE_GUARD) return 0;
    if (returns) {
        const uint8_t *b = (const uint8_t *)(uintptr_t)at;
        if (at - (uint32_t)(uintptr_t)m.BaseAddress < 7) return 0;
        int call = b[-5] == 0xE8;
        for (int n = 2; n <= 7; n++) call |= b[-n] == 0xFF && (b[1 - n] >> 3 & 7) == 2;
        if (!call) return 0;
    }
    if (!GetModuleFileNameA((HMODULE)m.AllocationBase, path, sizeof path)) return 0;
    const char *name = strrchr(path, '\\');
    uint32_t base = (uint32_t)(uintptr_t)m.AllocationBase;
    if (base == 0x400000) snprintf(out, size, "%X", (unsigned)at);
    else snprintf(out, size, "%s+%X", name ? name + 1 : path, (unsigned)(at - base));
    return 1;
}

/* The loader starts before us and has its own stack, so we find both through Windows. */
static void find_loader(void) {
    typedef LONG(WINAPI * Query)(HANDLE, int, void *, ULONG, ULONG *);
    struct { LONG status; const NT_TIB *block; void *ids[2]; ULONG_PTR affinity; LONG priority, base; } basic;
    THREADENTRY32 e = {.dwSize = sizeof e};
    Query query = (Query)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread");
    HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (list == INVALID_HANDLE_VALUE) return;
    for (BOOL more = Thread32First(list, &e); query && more && !g_loader; more = Thread32Next(list, &e)) {
        void *start = NULL;
        if (e.th32OwnerProcessID != GetCurrentProcessId()) continue;
        HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, e.th32ThreadID);
        if (!thread) continue;
        if (!query(thread, 9, &start, sizeof start, NULL) && (uint32_t)(uintptr_t)start == LOADER_START && !query(thread, 0, &basic, sizeof basic, NULL) && basic.block) {
            g_loader_stack_end = (uint32_t)(uintptr_t)basic.block->StackBase;
            g_loader = thread;
        } else CloseHandle(thread);
    }
    CloseHandle(list);
}

static void write_look(const Look *l, const char *who) {
    char line[2400], one[MAX_PATH + 20];
    if (!describe(l->at, 0, one, sizeof one)) snprintf(one, sizeof one, "?%X", (unsigned)l->at);
    int n = snprintf(line, sizeof line, "    after %u ms%s: %s", (unsigned)l->ms, who, one);
    if (l->file[0]) n += snprintf(line + n, sizeof line - (size_t)n, " [file %.260ls]", l->file);
    for (uint32_t k = 0, calls = 0; k < l->count && calls < MOST_CALLS; k++) {
        if (!describe(l->stack[k], 1, one, sizeof one)) continue;
        if (n + strlen(one) + 8 > sizeof line) break;
        n += snprintf(line + n, sizeof line - (size_t)n, " < %s", one);
        calls++;
    }
    line[n++] = '\r';
    line[n++] = '\n';
    put(g_pauses, line, n);
}

static void write_looks(int count, uint32_t ms) {
    char line[100];
    SYSTEMTIME t;
    GetLocalTime(&t);
    int n = snprintf(line, sizeof line, "%02d:%02d:%02d.%03d  a frame took %u ms\r\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, (unsigned)ms);
    put(g_pauses, line, n);
    for (int i = 0; i < count; i++) {
        write_look(&g_looks[i], "");
        if (g_loader_looks[i].count) write_look(&g_loader_looks[i], " the loader");
    }
}

static DWORD WINAPI watch(LPVOID unused) {
    (void)unused;
    for (int i = 0; i < FILE_CALLS; i++) g_file_calls[i].at = (uint32_t)(uintptr_t)GetProcAddress(GetModuleHandleA("ntdll.dll"), g_file_calls[i].name);
    find_loader();
    for (;;) {
        Sleep(3);
        uint32_t frame = g_frame, began = g_frame_began, last = 0;
        int count = 0;
        if (!began || (uint32_t)now_ms() - began < WATCH_AFTER_MS) continue;
        while (g_frame == frame) {
            uint32_t ms = (uint32_t)now_ms() - began;
            if (g_read_stacks && count < MOST_LOOKS && (!count || ms - last >= 9) && look(&g_looks[count], g_main, g_stack_end)) {
                g_loader_looks[count].count = 0;
                if (g_loader) look(&g_loader_looks[count], g_loader, g_loader_stack_end);
                g_looks[count].ms = g_loader_looks[count].ms = last = ms;
                count++;
            }
            Sleep(2);
        }
        write_looks(count, g_frame_began - began);
    }
    return 0;
}

static int stacks_wanted(void) {
    char path[MAX_PATH + 16];
    snprintf(path, sizeof path, "%sstacks.on", g_folder);
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

static void start_watching(void) {
    g_stack_end = (uint32_t)(uintptr_t)((NT_TIB *)NtCurrentTeb())->StackBase;
    g_read_stacks = stacks_wanted();
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main, 0, FALSE, DUPLICATE_SAME_ACCESS)) return;
    HANDLE thread = CreateThread(NULL, 0, watch, NULL, 0, NULL);
    if (!thread) return;
    SetThreadPriority(thread, THREAD_PRIORITY_HIGHEST);
    CloseHandle(thread);
}

static void each_frame(double start) {
    static double last, second;
    static uint32_t clock;
    static Point before;
    static int was_dead;
    double frame = start - last;
    last = start;
    g_frame_began = (uint32_t)start;
    g_frame++;
    if (!g_main) start_watching();
    if (!second || frame > 5000) { /* the first frame, or a save was loaded */
        if (second) event("nothing was drawn for %.1f seconds, for example while a save was loaded", frame / 1000);
        second = start;
        g_frame_count = 0;
        memset(g_part_ms, 0, sizeof g_part_ms);
        return;
    }
    g_frames[g_frame_count++ % MOST_FRAMES] = frame;
    int paused = AT(uint32_t, GAME_CLOCK) == clock;
    clock = AT(uint32_t, GAME_CLOCK);
    const uint8_t *me = cj();
    if (frame > LONG_FRAME_MS && !paused) event("a frame took %.0f ms: logic %.0f, scene %.0f, show %.0f in this second so far", frame, g_part_ms[LOGIC], g_part_ms[SCENE], g_part_ms[SHOW]);
    if (me) {
        const Point p = *place(me);
        if (before.x != 0 && fabsf(p.x - before.x) + fabsf(p.y - before.y) + fabsf(p.z - before.z) > MOVED) event("CJ was moved here from %.0f %.0f %.0f", before.x, before.y, before.z);
        before = p;
        int dead = *(const float *)(const void *)(me + 0x540) <= 0;
        if (dead && !was_dead) event("CJ is dead");
        was_dead = dead;
    }
    if (start - second < 1000) return;
    if (!paused) {
        look_at_icons();
        look_at_missions();
    }
    write_second((start - second) / 1000);
    second = start;
}

/* ------------------------------------------------------------------------------------------------------------------------------ hooks */

static void *replace_call(uint32_t at, void *target) {
    uint8_t *code = (uint8_t *)(uintptr_t)at;
    DWORD protection;
    if (code[0] != 0xE8 || !VirtualProtect(code, 5, PAGE_EXECUTE_READWRITE, &protection)) return NULL;
    int32_t *offset = (int32_t *)(void *)(code + 1);
    void *old_target = code + 5 + *offset;
    *offset = (int32_t)((uint8_t *)target - (code + 5));
    VirtualProtect(code, 5, protection, &protection);
    FlushInstructionCache(GetCurrentProcess(), code, 5);
    return old_target;
}

#define TIMED(part)                                                     \
    static int __cdecl timed_##part(int a, int b, int c, int d) {       \
        double start = now_ms();                                        \
        int result = g_part[part](a, b, c, d);                          \
        g_part_ms[part] += now_ms() - start;                            \
        return result;                                                  \
    }
TIMED(CHOOSE) TIMED(SCENE) TIMED(EFFECTS) TIMED(FLAT) TIMED(SHOW)

static int __cdecl timed_LOGIC(int a, int b, int c, int d) {
    static int hooked;
    double start = now_ms();
    each_frame(start);
    int result = g_part[LOGIC](a, b, c, d);
    g_part_ms[LOGIC] += now_ms() - start;
    if (!hooked) { /* now all other mods have put in their functions, and we measure them too */
        hooked = 1;
        static Part const timed[PARTS] = {NULL, timed_CHOOSE, timed_SCENE, timed_EFFECTS, timed_FLAT, timed_SHOW};
        for (int i = CHOOSE; i < PARTS; i++)
            if (!(g_part[i] = (Part)replace_call(PART[i].call, (void *)timed[i]))) event("we cannot measure %s", PART[i].name);
    }
    return result;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    DWORD n = GetModuleFileNameA(self, g_folder, MAX_PATH);
    char *name = strrchr(g_folder, '\\');
    if (!n || n >= MAX_PATH || !name) return TRUE;
    name[1] = 0;
    g_part[LOGIC] = (Part)replace_call(PART[LOGIC].call, (void *)timed_LOGIC);
    if (!g_part[LOGIC]) return TRUE;
    g_seconds = open_file("recorder", ".csv");
    g_events = open_file("events", ".txt");
    g_pauses = open_file("pauses", ".txt");
    static const char columns[] = "time,fps,mean_ms,middle_ms,p95_ms,longest_ms,uneven_ms,main_thread_percent,logic_ms,choose_ms,scene_ms,effects_ms,hud_ms,show_ms,waited_for_gpu_ms,present_ms,frames_shown,screen_refreshes,"
                                  "x,y,z,camera_x,camera_y,camera_z,interior,game_time,weekday,weather,people_street,people_scripts,cars,objects,things_drawn,streaming_mb,streaming_requests,memory_mb,free_address_mb,car_model,health,mission\r\n";
    put(g_seconds, columns, sizeof columns - 1);
    return TRUE;
}
