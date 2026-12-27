/* Runs the recorder in a small stand-in for the game: test_recorder.exe <folder with AppRecipes.Recorder.asi>
 * The program is linked to the address of the game, so that the add-on finds its calls and variables here. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static char g_memory[0x900000]; /* zeros at the variables of the game */
#define PUT(type, at, value) (*(volatile type *)(uintptr_t)(at) = (value))
static int g_calls[6];
static void work(int ms) { LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); do QueryPerformanceCounter(&b); while ((b.QuadPart - a.QuadPart) * 1000 < f.QuadPart * ms); }
#define STAND_IN(i, ms) static int __cdecl part##i(int a) { g_calls[i]++; work(ms); return a + i; }
STAND_IN(0, 2) STAND_IN(1, 1) STAND_IN(2, 5) STAND_IN(3, 1) STAND_IN(4, 1) STAND_IN(5, 3)
static int failed;
static void check(int ok, const char *what) { printf("%s  %s\n", ok ? "ok    " : "FAILED", what); failed += !ok; }
static int call_at(uint32_t at, int a) { /* run the call instruction like the game */
    uint8_t *code = (uint8_t *)(uintptr_t)at;
    return ((int(__cdecl *)(int))(void *)(code + 5 + *(int32_t *)(void *)(code + 1)))(a);
}
int main(int argc, char **argv) {
    static const uint32_t CALLS[6] = {0x53E981, 0x53E9F9, 0x53EABF, 0x53EAD3, 0x53EB12, 0x53EC01};
    int (*const parts[6])(int) = {part0, part1, part2, part3, part4, part5};
    char path[MAX_PATH], text[60000] = "";
    if (argc < 2 || (uintptr_t)g_memory > 0x530000 || (uintptr_t)g_memory + sizeof g_memory < 0xC90000) return printf("linked to another address: %p\n", (void *)g_memory), 2;
    for (int i = 0; i < 6; i++) {
        PUT(uint8_t, CALLS[i], 0xE8);
        PUT(int32_t, CALLS[i] + 1, (int32_t)((uint8_t *)(void *)parts[i] - (uint8_t *)(uintptr_t)(CALLS[i] + 5)));
    }
    static int visible = 321;
    static uint8_t cj[0x7C4], space[0x2000], script[0xE0];
    static uint8_t bodies[4 * 0x7C4], flags[4] = {0, 0, 0x80, 0};
    static struct { void *things; void *flags; int size; } people = {bodies, flags, 4}, nothing = {NULL, NULL, 0};
    bodies[0x484] = 2; bodies[0x7C4 + 0x484] = 1; bodies[3 * 0x7C4 + 0x484] = 1;
    PUT(uint8_t, 0x553521, 0xA1); PUT(int *, 0x553522, &visible);
    PUT(void *, 0xB7CD98, cj); PUT(void *, 0xB74490, &people); PUT(void *, 0xB74494, &nothing); PUT(void *, 0xB7449C, &nothing); PUT(void *, 0x468D5E, space);
    *(float *)(void *)(cj + 4) = 100; *(float *)(void *)(cj + 8) = 200; *(float *)(void *)(cj + 0x540) = 88;
    snprintf(path, sizeof path, "%s\\AppRecipes.Recorder.asi", argv[1]);
    /* a stand-in for the thread that reads models: it only waits */
    static const uint8_t waits[] = {0x68, 0xFF, 0xFF, 0xFF, 0xFF, 0xB8, 0, 0, 0, 0, 0xFF, 0xD0, 0xEB, 0xF2};
    memcpy((void *)(uintptr_t)0x406560, waits, sizeof waits);
    PUT(void *, 0x406566, (void *)Sleep);
    DWORD old;
    VirtualProtect((void *)(uintptr_t)0x406560, 64, PAGE_EXECUTE_READWRITE, &old);
    CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)(uintptr_t)0x406560, NULL, 0, NULL);
    check(LoadLibraryA(path) != NULL, "the add-on loads");
    int wrong = 0;
    for (int frame = 0; frame < 330; frame++) {
        PUT(uint32_t, 0xB7CB84, 1000 + 16 * frame);
        if (frame == 120) { PUT(uint8_t, 0xBA86F0 + 0x25, 2); PUT(uint8_t, 0xBA86F0 + 0x24, 32); PUT(float, 0xBA86F0 + 8, 555); PUT(float, 0xBA86F0 + 12, 666); }
        if (frame == 170) { *(int *)(void *)(space + 1636) = 1; memcpy(script + 8, "TFARM", 6); script[0xDC] = 1; PUT(void *, 0xA8B42C, script); PUT(uint8_t, 0xBA86F0 + 0x25, 0); }
        if (frame == 240) { *(int *)(void *)(space + 1636) = 0; PUT(void *, 0xA8B42C, NULL); *(float *)(void *)(cj + 4) = 900; }
        if (frame == 260) work(80);
        if (frame == 290) for (DWORD t = GetTickCount(); GetTickCount() - t < 120;) GetFileAttributesA("C:\\Windows\\no_such_file_of_the_recorder.txt");
        for (int i = 0; i < 6; i++) wrong += call_at(CALLS[i], 7) != 7 + i;
    }
    check(!wrong && g_calls[0] == 330 && g_calls[5] == 330, "every part of the game still runs, with its arguments and results");
    snprintf(path, sizeof path, "%s\\recorder.csv", argv[1]);
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    DWORD n = 0;
    check(f != INVALID_HANDLE_VALUE && ReadFile(f, text, sizeof text - 1, &n, NULL) && n > 200, "it writes while the game runs");
    printf("%s", text);
    int commas[2] = {0}, line = 0;
    for (char *c = text; *c && line < 2; c++) { if (*c == '\n') line++; else if (*c == ',') commas[line]++; }
    check(commas[0] == commas[1], "every column has a name");
    memset(text, 0, sizeof text);
    snprintf(path, sizeof path, "%s\\events.txt", argv[1]);
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    check(ReadFile(f, text, sizeof text - 1, &n, NULL), "and the events");
    printf("%s", text);
    static const char *const expected[] = {"map icon 32 at 555 666 is there", "map icon 32 at 555 666 is gone", "TFARM starts", "TFARM has ended", "CJ was moved here", "a frame took"};
    for (int i = 0; i < 6; i++) check(strstr(text, expected[i]) != NULL, expected[i]);
    Sleep(60);
    memset(text, 0, sizeof text);
    snprintf(path, sizeof path, "%s\\pauses.txt", argv[1]);
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    check(ReadFile(f, text, sizeof text - 1, &n, NULL), "and the pauses");
    printf("%s", text);
    int pauses = 0, looks = 0, stacks;
    snprintf(path, sizeof path, "%s\\stacks.on", argv[1]);
    stacks = GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
    for (char *c = text; (c = strstr(c, "a frame took")); c++) pauses++;
    for (char *c = text; (c = strstr(c, "after ")); c++) looks++;
    if (stacks) {
        check(pauses >= 1 && looks >= 3, "it looks several times into the long frame");
        check(strstr(text, "the loader: ntdll.dll") != NULL && strstr(text, "< 40656C") != NULL, "it also looks at the thread that reads models");
        check(strstr(text, "no_such_file_of_the_recorder.txt]") != NULL, "and writes the name of a file that Windows is looking up");
        check(strstr(text, " < ") != NULL, "and writes the calls on the stack");
    } else check(pauses >= 1 && !looks, "it writes the long frames and does not stop the game for them");
    printf("%d failed\n", failed);
    fflush(stdout);
    ExitProcess((UINT)failed);
}
