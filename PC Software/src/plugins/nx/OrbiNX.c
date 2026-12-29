/*
 * OrbiNX - native, in-process navigation plugin for Siemens NX.
 *
 * NX loads this DLL through UGII_3DCONNEXION_LIBRARY and calls the normal
 * Open API startup entry point (ufsta).  The plugin owns a hidden, message-only
 * window and a 60 Hz timer on NX's UI thread.  It reads the Orbi Studio shared
 * memory block and drives the work view through the public UF_VIEW API.
 *
 * No NX import library is linked: the two NX DLLs are resolved at startup, so
 * the same binary is easy to build with Zig/Clang and has no NX SDK link
 * dependency.  The only non-system runtime dependency is OrbiStudio.exe's
 * existing Local\OrbiRuntime mapping.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ------------------------------------------------------------------------- */
/* Orbi Studio shared memory contract (also see OrbiSharedState.h).           */
/* ------------------------------------------------------------------------- */

#pragma pack(push, 8)
typedef struct OrbiRuntimeState
{
    uint32_t magic;
    uint32_t version;
    uint32_t seq;
    uint32_t flags;
    float    axis[6];
    uint32_t buttons;
    float    period;
    uint32_t rateHz;
    char     deviceName[64];
} OrbiRuntimeState;
#pragma pack(pop)

typedef char orbi_size_check[(sizeof(OrbiRuntimeState) == 116) ? 1 : -1];
typedef char orbi_offset_axis[(offsetof(OrbiRuntimeState, axis) == 16) ? 1 : -1];
typedef char orbi_offset_buttons[(offsetof(OrbiRuntimeState, buttons) == 40) ? 1 : -1];
typedef char orbi_offset_period[(offsetof(OrbiRuntimeState, period) == 44) ? 1 : -1];
typedef char orbi_offset_name[(offsetof(OrbiRuntimeState, deviceName) == 52) ? 1 : -1];

enum
{
    ORBI_MAGIC              = 0x4F524249u,
    ORBI_VERSION            = 1u,
    ORBI_FLAG_CONNECTED     = 1u << 0,
    ORBI_FLAG_OUTPUT_ON     = 1u << 1,
    ORBI_MAX_AXES           = 6
};

/* ------------------------------------------------------------------------- */
/* NX Open API, resolved at runtime.                                         */
/* ------------------------------------------------------------------------- */

typedef unsigned int nx_tag_t;

typedef int (*fn_initialize)(void);
typedef int (*fn_terminate)(void);
typedef int (*fn_ask_work_view)(nx_tag_t* work_view);
typedef int (*fn_ask_rotation)(nx_tag_t view, double matrix[9]);
typedef int (*fn_ask_center)(nx_tag_t view, double center[3]);
typedef int (*fn_ask_zoom_scale)(nx_tag_t view, double* scale);
typedef int (*fn_rotate_view)(nx_tag_t view, double axis[3], double angle_deg, int count);
typedef int (*fn_pan_view)(nx_tag_t view, double center[3]);
typedef int (*fn_set_scale)(nx_tag_t view, double scale);

typedef void* (__cdecl *fn_nx_get_session)(void);
typedef void* (__cdecl *fn_nx_session_parts)(void* self);
typedef void* (__cdecl *fn_nx_parts_base_work)(void* self);
typedef void* (__cdecl *fn_nx_part_modeling_views)(void* self);
typedef void* (__cdecl *fn_nx_views_work_view)(void* self);
typedef void (__cdecl *fn_nx_view_concat5)(void* self, const double* translation, double scale,
                                           const double* center_of_rotation,
                                           const double* rotation_axis, double angle_rad);
typedef void (__cdecl *fn_nx_view_concat2)(void* self, const double* translation, double scale);

static HMODULE       g_libufun;
static HMODULE       g_libugopenint;
static HMODULE       g_libnxopencpp;
static fn_nx_get_session        p_nx_get_session;
static fn_nx_session_parts      p_nx_session_parts;
static fn_nx_parts_base_work    p_nx_parts_base_work;
static fn_nx_part_modeling_views p_nx_part_modeling_views;
static fn_nx_views_work_view    p_nx_views_work_view;
static fn_nx_view_concat5       p_nx_view_concat5;
static fn_nx_view_concat2       p_nx_view_concat2;
static int g_nxopen_ready;
static fn_initialize     p_initialize;
static fn_terminate      p_terminate;
static fn_ask_work_view  p_ask_work_view;
static fn_ask_rotation   p_ask_rotation;
static fn_ask_center     p_ask_center;
static fn_ask_zoom_scale p_ask_zoom_scale;
static fn_rotate_view    p_rotate_view;
static fn_pan_view       p_pan_view;
static fn_set_scale      p_set_scale;

/* ------------------------------------------------------------------------- */
/* Tunables.  nx-tuning.ini is re-read while NX is running.                   */
/* ------------------------------------------------------------------------- */

#define CONFIG_FILE_NAME "nx-tuning.ini"
#define LOG_FILE_NAME    "orbi-nx.log"

typedef struct NxTuning
{
    double gain;           /* overall speed multiplier                           */
    double rotationSpeed;  /* radians/second at full rotation axis               */
    double panSpeed;       /* screen heights/second at full translation axis     */
    double zoomSpeed;      /* natural-log scale factor per second                */
    double deadzone;       /* per-axis radial deadzone                           */
    double panBase;        /* world units across the viewport at zoom scale 1.0  */
    int    sign[6];        /* TX TY TZ RX RY RZ                                  */
    int    verbose;
    int    pollMs;
    char   stateName[80];
} NxTuning;

static NxTuning g_cfg;

static void logLine(const char* fmt, ...);

static void tuningDefaults(NxTuning* c)
{
    memset(c, 0, sizeof(*c));
    c->gain          = 1.0;
    c->rotationSpeed = 2.16;
    c->panSpeed      = 1.04;
    c->zoomSpeed     = 1.4;
    c->deadzone      = 0.0;
    c->panBase       = 80.0;
    /*
     * Calibrated on the reference Orbi device + NX 2312:
     *   X / Y are direct; Z / Rx / Ry / Rz are reversed.
     * Keep the signs here so a missing or partial nx-tuning.ini has the
     * corrected hardware behavior by default.
     */
    c->sign[0] = 1;    /* TX */
    c->sign[1] = 1;    /* TY */
    c->sign[2] = -1;   /* TZ / zoom */
    c->sign[3] = -1;   /* RX */
    c->sign[4] = -1;   /* RY */
    c->sign[5] = -1;   /* RZ */
    c->verbose       = 0;
    c->pollMs        = 16;
    strcpy(c->stateName, "OrbiRuntime");
}

static char* trimLine(char* s)
{
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
        ++s;
    char* end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
        --end;
    *end = '\0';
    return s;
}

static int parseSign(const char* value)
{
    return (atof(value) < 0.0) ? -1 : 1;
}

static void loadConfig(void)
{
    NxTuning n;
    tuningDefaults(&n);

    char path[MAX_PATH];
    char appData[MAX_PATH] = {0};
    if (GetEnvironmentVariableA("APPDATA", appData, MAX_PATH) > 0)
    {
        char dir[MAX_PATH];
        snprintf(dir, sizeof(dir), "%s\\Orbi", appData);
        CreateDirectoryA(dir, NULL);
        snprintf(path, sizeof(path), "%s\\%s", dir, CONFIG_FILE_NAME);
        FILE* f = fopen(path, "rb");
        if (f)
        {
            char line[512];
            while (fgets(line, sizeof(line), f))
            {
                char* text = trimLine(line);
                if (*text == '\0' || *text == '#' || *text == ';' || *text == '[')
                    continue;
                char* eq = strchr(text, '=');
                if (!eq)
                    continue;
                *eq = '\0';
                char* key = trimLine(text);
                char* val = trimLine(eq + 1);

                if (_stricmp(key, "gain") == 0)              n.gain = atof(val);
                else if (_stricmp(key, "rot") == 0)         n.rotationSpeed = atof(val);
                else if (_stricmp(key, "pan") == 0)         n.panSpeed = atof(val);
                else if (_stricmp(key, "zoom") == 0)        n.zoomSpeed = atof(val);
                else if (_stricmp(key, "deadzone") == 0)    n.deadzone = atof(val);
                else if (_stricmp(key, "pan_base") == 0)    n.panBase = atof(val);
                else if (_stricmp(key, "signTX") == 0 ||
                         _stricmp(key, "signX") == 0)       n.sign[0] = parseSign(val);
                else if (_stricmp(key, "signTY") == 0 ||
                         _stricmp(key, "signY") == 0)       n.sign[1] = parseSign(val);
                else if (_stricmp(key, "signTZ") == 0 ||
                         _stricmp(key, "signZ") == 0)       n.sign[2] = parseSign(val);
                else if (_stricmp(key, "signRX") == 0)      n.sign[3] = parseSign(val);
                else if (_stricmp(key, "signRY") == 0)      n.sign[4] = parseSign(val);
                else if (_stricmp(key, "signRZ") == 0)      n.sign[5] = parseSign(val);
                else if (_stricmp(key, "verbose") == 0)     n.verbose = atoi(val);
                else if (_stricmp(key, "poll_ms") == 0)     n.pollMs = atoi(val);
                else if (_stricmp(key, "state") == 0)
                {
                    strncpy(n.stateName, val, sizeof(n.stateName) - 1);
                    n.stateName[sizeof(n.stateName) - 1] = '\0';
                }
            }
            fclose(f);
        }
    }

    if (!(n.gain > 0.001 && n.gain < 1000.0))             n.gain = 1.0;
    if (!(n.rotationSpeed > 0.01 && n.rotationSpeed < 100.0)) n.rotationSpeed = 2.16;
    if (!(n.panSpeed > 0.001 && n.panSpeed < 100.0))      n.panSpeed = 1.04;
    if (!(n.zoomSpeed > 0.01 && n.zoomSpeed < 100.0))     n.zoomSpeed = 1.4;
    if (!(n.deadzone >= 0.0 && n.deadzone < 0.8))         n.deadzone = 0.0;
    if (!(n.panBase > 0.01 && n.panBase < 1.0e7))        n.panBase = 80.0;
    if (n.pollMs < 5) n.pollMs = 5;
    if (n.pollMs > 100) n.pollMs = 100;
    if (n.stateName[0] == '\0')
        strcpy(n.stateName, "OrbiRuntime");

    g_cfg = n;
}

/* ------------------------------------------------------------------------- */
/* Logging and time.                                                         */
/* ------------------------------------------------------------------------- */

static FILE* g_log;
static int   g_logWantedVerbose;

static void logOpen(void)
{
    char appData[MAX_PATH] = {0};
    if (GetEnvironmentVariableA("APPDATA", appData, MAX_PATH) == 0)
        return;
    char dir[MAX_PATH];
    snprintf(dir, sizeof(dir), "%s\\Orbi", appData);
    CreateDirectoryA(dir, NULL);
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%s\\%s", dir, LOG_FILE_NAME);
    g_log = fopen(path, "wb");
    if (!g_log)
        return;
    setvbuf(g_log, NULL, _IONBF, 0);
    logLine("==== OrbiNX log opened ====");
}

static void logLine(const char* fmt, ...)
{
    if (!g_log)
        return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(g_log, "%02u:%02u:%02u.%03u ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list args;
    va_start(args, fmt);
    vfprintf(g_log, fmt, args);
    va_end(args);
    fputc('\n', g_log);
}

static LARGE_INTEGER g_qpcFreq;
static double nowSeconds(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)g_qpcFreq.QuadPart;
}

static unsigned long long g_ticks;
static double g_lastFrameTime;
static double g_lastConfigRead;

/* ------------------------------------------------------------------------- */
/* Shared memory input.                                                      */
/* ------------------------------------------------------------------------- */

static HANDLE            g_map;
static const void*       g_view;
static uint32_t          g_lastSeq;
static int               g_haveSeq;
static double            g_lastSeqChange;
static double            g_lastOpenAttempt;
static int               g_connectedNow;
static int               g_focusedNow;
static int               g_moving;
static int               g_poseValid;
static nx_tag_t          g_poseView;
static double            g_poseCenter[3];
static double            g_poseScale;

static void closeShared(void)
{
    if (g_view) { UnmapViewOfFile(g_view); g_view = NULL; }
    if (g_map)  { CloseHandle(g_map); g_map = NULL; }
    g_haveSeq = 0;
}

static int openShared(void)
{
    if (g_view)
        return 1;

    char full[160];
    if (_strnicmp(g_cfg.stateName, "Local\\", 6) == 0 ||
        _strnicmp(g_cfg.stateName, "Global\\", 7) == 0)
        snprintf(full, sizeof(full), "%s", g_cfg.stateName);
    else
        snprintf(full, sizeof(full), "Local\\%s", g_cfg.stateName);

    wchar_t wide[320];
    int chars = MultiByteToWideChar(CP_UTF8, 0, full, -1, wide, (int)(sizeof(wide) / sizeof(wide[0])));
    if (chars <= 0)
        return 0;

    HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, wide);
    if (!map)
        return 0;
    void* view = MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(OrbiRuntimeState));
    if (!view)
    {
        CloseHandle(map);
        return 0;
    }

    g_map = map;
    g_view = view;
    g_haveSeq = 0;
    g_lastSeq = 0;
    g_lastSeqChange = nowSeconds();
    g_lastOpenAttempt = nowSeconds();
    logLine("shared memory connected: %s view=%p", full, view);
    return 1;
}

static int isForegroundOwned(void)
{
    HWND hwnd = GetForegroundWindow();
    if (!hwnd)
        return 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid == GetCurrentProcessId();
}

/*
 * Returns 1 when a fresh, connected and enabled state is available.
 * Also updates sequence liveness, focus and connection state.
 */
static int pollShared(OrbiRuntimeState* out, double now, int* seqChanged)
{
    *seqChanged = 0;
    if (!g_view)
    {
        if (now - g_lastOpenAttempt >= 0.35)
        {
            g_lastOpenAttempt = now;
            openShared();
        }
        g_connectedNow = 0;
        return 0;
    }

    const volatile OrbiRuntimeState* src = (const volatile OrbiRuntimeState*)g_view;
    OrbiRuntimeState tmp;
    uint32_t seq1 = src->seq;
    MemoryBarrier();
    memcpy(&tmp, g_view, sizeof(tmp));
    MemoryBarrier();
    uint32_t seq2 = src->seq;
    if (seq1 != seq2)
    {
        out->seq = 0;
        out->flags = 0;
        memset(out->axis, 0, sizeof(out->axis));
        return 0;
    }

    if (tmp.magic != ORBI_MAGIC || tmp.version != ORBI_VERSION)
    {
        static double lastBad;
        if (now - lastBad > 2.0)
            logLine("ignoring shared memory with bad header magic=%08X version=%u", tmp.magic, tmp.version);
        lastBad = now;
        g_connectedNow = 0;
        return 0;
    }

    if (!g_haveSeq || tmp.seq != g_lastSeq)
    {
        *seqChanged = g_haveSeq && tmp.seq != g_lastSeq;
        g_haveSeq = 1;
        g_lastSeq = tmp.seq;
        g_lastSeqChange = now;
    }
    else if (now - g_lastSeqChange > 3.0)
    {
        /* OrbiStudio restarted and our old handle keeps a dead object alive. */
        logLine("shared memory stopped updating for 3 s; reopening %s", g_cfg.stateName);
        closeShared();
        g_connectedNow = 0;
        g_lastOpenAttempt = 0;
        return 0;
    }

    *out = tmp;
    g_connectedNow = (tmp.flags & ORBI_FLAG_CONNECTED) != 0;
    return 1;
}

/* ------------------------------------------------------------------------- */
/* View control.                                                             */
/* ------------------------------------------------------------------------- */

static int apiLoad(void)
{
    g_libufun = LoadLibraryW(L"libufun.dll");
    g_libugopenint = LoadLibraryW(L"libugopenint.dll");
    if (!g_libufun || !g_libugopenint)
    {
        logLine("LoadLibrary failed: libufun=%p libugopenint=%p err=%lu", g_libufun, g_libugopenint, GetLastError());
        return 0;
    }

    p_initialize     = (fn_initialize)GetProcAddress(g_libufun, "UF_initialize");
    p_terminate      = (fn_terminate)GetProcAddress(g_libufun, "UF_terminate");
    p_ask_work_view  = (fn_ask_work_view)GetProcAddress(g_libufun, "UF_VIEW_ask_work_view");
    p_ask_rotation   = (fn_ask_rotation)GetProcAddress(g_libufun, "UF_VIEW_ask_rotation");
    p_ask_center     = (fn_ask_center)GetProcAddress(g_libufun, "UF_VIEW_ask_center");
    p_set_scale      = (fn_set_scale)GetProcAddress(g_libufun, "UF_VIEW_set_scale");
    p_rotate_view    = (fn_rotate_view)GetProcAddress(g_libugopenint, "UF_VIEW_rotate_view");
    p_pan_view       = (fn_pan_view)GetProcAddress(g_libugopenint, "UF_VIEW_pan_view");
    p_ask_zoom_scale = (fn_ask_zoom_scale)GetProcAddress(g_libugopenint, "UF_VIEW_ask_zoom_scale");

    if (!p_initialize || !p_terminate || !p_ask_work_view || !p_ask_rotation ||
        !p_ask_center || !p_ask_zoom_scale || !p_rotate_view || !p_pan_view || !p_set_scale)
    {
        logLine("missing NX API pointers: init=%p term=%p work=%p rot=%p center=%p scale=%p "
                "rotate=%p pan=%p setscale=%p",
                p_initialize, p_terminate, p_ask_work_view, p_ask_rotation, p_ask_center,
                p_ask_zoom_scale, p_rotate_view, p_pan_view, p_set_scale);
        return 0;
    }
    logLine("NX API resolved: libufun=%p libugopenint=%p", g_libufun, g_libugopenint);

    g_libnxopencpp = GetModuleHandleW(L"libnxopencpp.dll");
    if (!g_libnxopencpp)
        g_libnxopencpp = LoadLibraryW(L"libnxopencpp.dll");
    if (g_libnxopencpp)
    {
        p_nx_get_session = (fn_nx_get_session)GetProcAddress(g_libnxopencpp,
            "?GetSession@Session@NXOpen@@SAPEAV12@XZ");
        p_nx_session_parts = (fn_nx_session_parts)GetProcAddress(g_libnxopencpp,
            "?Parts@Session@NXOpen@@QEAAPEAVPartCollection@2@XZ");
        p_nx_parts_base_work = (fn_nx_parts_base_work)GetProcAddress(g_libnxopencpp,
            "?BaseWork@PartCollection@NXOpen@@QEAAPEAVBasePart@2@XZ");
        p_nx_part_modeling_views = (fn_nx_part_modeling_views)GetProcAddress(g_libnxopencpp,
            "?ModelingViews@BasePart@NXOpen@@QEAAPEAVModelingViewCollection@2@XZ");
        p_nx_views_work_view = (fn_nx_views_work_view)GetProcAddress(g_libnxopencpp,
            "?WorkView@ModelingViewCollection@NXOpen@@QEAAPEAVModelingView@2@XZ");
        p_nx_view_concat5 = (fn_nx_view_concat5)GetProcAddress(g_libnxopencpp,
            "?Concatenate@View@NXOpen@@QEAAXAEBUPoint3d@2@N0AEBUVector3d@2@N@Z");
        p_nx_view_concat2 = (fn_nx_view_concat2)GetProcAddress(g_libnxopencpp,
            "?Concatenate@View@NXOpen@@QEAAXAEBUPoint3d@2@N@Z");
    }
    g_nxopen_ready = p_nx_get_session && p_nx_session_parts && p_nx_parts_base_work &&
        p_nx_part_modeling_views && p_nx_views_work_view && p_nx_view_concat5 && p_nx_view_concat2;
    logLine("NXOpen View::Concatenate ready=%d lib=%p session=%p parts=%p work=%p views=%p concat5=%p concat2=%p",
            g_nxopen_ready, g_libnxopencpp, p_nx_get_session, p_nx_session_parts, p_nx_parts_base_work,
            p_nx_part_modeling_views, p_nx_views_work_view, p_nx_view_concat5, p_nx_view_concat2);
    return 1;
}

static void* nxOpenWorkView(void)
{
    if (!g_nxopen_ready)
        return NULL;
    void* session = p_nx_get_session();
    if (!session)
        return NULL;
    void* parts = p_nx_session_parts(session);
    if (!parts)
        return NULL;
    void* part = p_nx_parts_base_work(parts);
    if (!part)
        return NULL;
    void* views = p_nx_part_modeling_views(part);
    if (!views)
        return NULL;
    return p_nx_views_work_view(views);
}

static double applyDeadzone(double value, double deadzone)
{
    double a = fabs(value);
    if (a <= deadzone)
        return 0.0;
    return (value > 0.0 ? 1.0 : -1.0) * ((a - deadzone) / (1.0 - deadzone));
}

static int allAxesZero(const double axes[6])
{
    for (int i = 0; i < 6; ++i)
        if (fabs(axes[i]) > 1e-7)
            return 0;
    return 1;
}

static double clampd(double v, double lo, double hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void describeAxes(const double axes[6], char* out, size_t size)
{
    snprintf(out, size, "%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",
             axes[0], axes[1], axes[2], axes[3], axes[4], axes[5]);
}

static void tick(void)
{
    ++g_ticks;
    double now = nowSeconds();
    double dt = 0.0;
    if (g_lastFrameTime > 0.0)
        dt = clampd(now - g_lastFrameTime, 0.0, 0.05);
    g_lastFrameTime = now;

    if (now - g_lastConfigRead > 0.4)
    {
        char oldState[80];
        strcpy(oldState, g_cfg.stateName);
        loadConfig();
        g_lastConfigRead = now;
        if (strcmp(oldState, g_cfg.stateName) != 0)
        {
            logLine("shared state name changed '%s' -> '%s'", oldState, g_cfg.stateName);
            closeShared();
        }
        g_logWantedVerbose = g_cfg.verbose;
    }

    OrbiRuntimeState state;
    memset(&state, 0, sizeof(state));
    int seqChanged = 0;
    int haveState = pollShared(&state, now, &seqChanged);

    int foreground = isForegroundOwned();
    if (foreground != g_focusedNow)
    {
        g_focusedNow = foreground;
        logLine("NX foreground=%d", foreground);
    }

    const int connected = haveState && g_connectedNow;
    /*
     * FlagOutputOn means Orbi Studio's simulated-mouse output is enabled,
     * not that the six-axis shared-memory stream is valid.  In CAD workflows
     * the user normally turns simulated mouse OFF.  The CATIA bridge has
     * always consumed the axes with only FlagConnected, and NX does the same.
     */
    const int outputOn = haveState && ((state.flags & ORBI_FLAG_OUTPUT_ON) != 0);
    const int fresh = haveState && (now - g_lastSeqChange) < 0.30;
    const int active = connected && foreground && fresh;

    double axes[6] = {0, 0, 0, 0, 0, 0};
    if (active)
    {
        for (int i = 0; i < 6; ++i)
        {
            double v = (double)state.axis[i] * (double)g_cfg.sign[i];
            /* Orbi Studio may publish extended output above 100%. */
            v = applyDeadzone(clampd(v, -4.0, 4.0), g_cfg.deadzone);
            axes[i] = v * g_cfg.gain;
        }
    }

    const int moving = !allAxesZero(axes);
    if (moving != g_moving)
    {
        g_moving = moving;
        if (moving)
        {
            char a[96];
            describeAxes(axes, a, sizeof(a));
            logLine("motion start axes=[%s] gain=%.3f", a, g_cfg.gain);
        }
        else
            logLine("motion stop");
    }

    if (!moving)
    {
        g_poseValid = 0;
        if (g_cfg.verbose && (g_ticks % 30u) == 0u)
            logLine("idle t=%llu haveState=%d connected=%d output=%d fg=%d fresh=%d seq=%u flags=%u",
                    g_ticks, haveState, connected, outputOn, foreground, fresh, state.seq, state.flags);
        return;
    }

    if (dt <= 0.0)
        dt = 1.0 / 60.0;

    if (p_initialize() != 0)
    {
        static double lastInitLog;
        g_poseValid = 0;
        if (now - lastInitLog > 2.0)
            logLine("UF_initialize failed; skipping frame");
        lastInitLog = now;
        return;
    }

    nx_tag_t view = 0;
    int rcWork = p_ask_work_view(&view);
    if (rcWork != 0 || view == 0)
    {
        static double lastNoViewLog;
        g_poseValid = 0;
        if (now - lastNoViewLog > 2.0)
            logLine("UF_VIEW_ask_work_view failed rc=%d view=%u", rcWork, view);
        lastNoViewLog = now;
        p_terminate();
        return;
    }

    double rotBefore[9] = {0};
    double centerBefore[3] = {0};
    double scaleBefore = 0.0;
    int rcRot0 = p_ask_rotation(view, rotBefore);
    int rcCenter = p_ask_center(view, centerBefore);
    int rcScale0 = p_ask_zoom_scale(view, &scaleBefore);

    if (!g_poseValid || g_poseView != view)
    {
        memcpy(g_poseCenter, centerBefore, sizeof(g_poseCenter));
        g_poseScale = (rcScale0 == 0 && scaleBefore > 0.0) ? scaleBefore : 1.0;
        g_poseView = view;
        g_poseValid = (rcCenter == 0 && rcScale0 == 0 && scaleBefore > 0.0) ? 1 : 0;
    }

    double rotAxis[3] = { axes[3], axes[4], axes[5] };
    double rotMag = sqrt(rotAxis[0] * rotAxis[0] + rotAxis[1] * rotAxis[1] + rotAxis[2] * rotAxis[2]);
    int rcRotate = 0;
    int rcPan = 0;
    int rcScaleSet = 0;
    double newScale = 0.0;
    double panStep = 0.0;
    const double* rotNow = (rcRot0 == 0) ? rotBefore : NULL;
    double identity[9] = {1,0,0, 0,1,0, 0,0,1};
    if (!rotNow) rotNow = identity;

    void* nxView = nxOpenWorkView();
    if (nxView)
    {
        g_poseValid = 0;
        double baseScale = (rcScale0 == 0 && scaleBefore > 0.0) ? scaleBefore : 1.0;
        panStep = (g_cfg.panBase / clampd(baseScale, 0.01, 1000000.0)) * g_cfg.panSpeed * dt;
        double translation[3] = { axes[0] * panStep, axes[1] * panStep, 0.0 };
        double factor = exp(clampd(axes[2] * g_cfg.zoomSpeed * dt, -0.04, 0.04));
        newScale = baseScale * factor;
        if (rotMag > 1e-7)
        {
            double unit[3] = { rotAxis[0] / rotMag, rotAxis[1] / rotMag, rotAxis[2] / rotMag };
            double unitAbs[3];
            for (int j = 0; j < 3; ++j)
                unitAbs[j] = unit[0] * rotNow[j] + unit[1] * rotNow[3 + j] + unit[2] * rotNow[6 + j];
            double origin[3] = {0.0, 0.0, 0.0};
            double angleRad = clampd(rotMag * g_cfg.rotationSpeed * dt, -0.042, 0.042);
            p_nx_view_concat5(nxView, translation, factor, origin, unitAbs, angleRad);
        }
        else
        {
            p_nx_view_concat2(nxView, translation, factor);
        }
    }
    else
    {
        if (rotMag > 1e-7)
        {
            double unit[3] = { rotAxis[0] / rotMag, rotAxis[1] / rotMag, rotAxis[2] / rotMag };
            double angleRad = clampd(rotMag * g_cfg.rotationSpeed * dt, -0.042, 0.042);
            double angleDeg = angleRad * (180.0 / 3.14159265358979323846);
            rcRotate = p_rotate_view(view, unit, angleDeg, 1);
        }
        double scaleForUse = g_poseValid ? g_poseScale : ((rcScale0 == 0 && scaleBefore > 0.0) ? scaleBefore : 1.0);
        panStep = (g_cfg.panBase / clampd(scaleForUse, 0.01, 1000000.0)) * g_cfg.panSpeed * dt;
        if (fabs(axes[0]) > 1e-7 || fabs(axes[1]) > 1e-7)
        {
            double center[3];
            memcpy(center, g_poseValid ? g_poseCenter : centerBefore, sizeof(center));
            for (int i = 0; i < 3; ++i)
                center[i] += rotNow[i] * axes[0] * panStep + rotNow[3 + i] * axes[1] * panStep;
            rcPan = p_pan_view(view, center);
            if (rcPan == 0)
            {
                if (g_poseValid)
                    memcpy(g_poseCenter, center, sizeof(center));
            }
            else
            {
                g_poseValid = 0;
            }
        }
        if (fabs(axes[2]) > 1e-7)
        {
            double factor = exp(clampd(axes[2] * g_cfg.zoomSpeed * dt, -0.04, 0.04));
            double base = g_poseValid ? g_poseScale : scaleForUse;
            newScale = base * factor;
            if (newScale > 0.0 && isfinite(newScale))
            {
                rcScaleSet = p_set_scale(view, newScale);
                if (rcScaleSet == 0)
                {
                    if (g_poseValid)
                        g_poseScale = newScale;
                }
                else
                {
                    g_poseValid = 0;
                }
            }
        }
    }

    if (g_cfg.verbose && ((g_ticks % 5u) == 0u || seqChanged))
    {
        double rotAfter[9] = {0};
        double centerAfter[3] = {0};
        double scaleAfter = 0.0;
        int r1 = p_ask_rotation(view, rotAfter);
        int r2 = p_ask_center(view, centerAfter);
        int r3 = p_ask_zoom_scale(view, &scaleAfter);
        char a[96];
        describeAxes(axes, a, sizeof(a));
        logLine("tick=%llu dt=%.4f axes=[%s] focus=%d seq=%u flags=%u view=%u nxopen=%d "
                "ask(rot=%d center=%d scale=%d) pre(rot=%d c=%.4f,%.4f,%.4f s=%.6f) "
                "ids(rot=%d pan=%d setscale=%d) step=%.7f newScale=%.6f "
                "post(rot=%d c=%.4f,%.4f,%.4f s=%.6f) "
                "m0=%.5f,%.5f,%.5f m1=%.5f,%.5f,%.5f m2=%.5f,%.5f,%.5f",
                g_ticks, dt, a, foreground, state.seq, state.flags, view, nxView != NULL,
                rcRot0, rcCenter, rcScale0,
                rcRot0, centerBefore[0], centerBefore[1], centerBefore[2], scaleBefore,
                rcRotate, rcPan, rcScaleSet, panStep, newScale,
                r1, centerAfter[0], centerAfter[1], centerAfter[2], scaleAfter,
                rotBefore[0], rotBefore[1], rotBefore[2],
                rotBefore[3], rotBefore[4], rotBefore[5],
                rotBefore[6], rotBefore[7], rotBefore[8]);
        logLine("  rotBase = %.5f,%.5f,%.5f | %.5f,%.5f,%.5f | %.5f,%.5f,%.5f; ids center=%d",
                rotNow[0], rotNow[1], rotNow[2], rotNow[3], rotNow[4], rotNow[5],
                rotNow[6], rotNow[7], rotNow[8], rcCenter);
        (void)r2;
        (void)r3;
    }

    p_terminate();
}

/* ------------------------------------------------------------------------- */
/* Hidden window and NX exports.                                             */
/* ------------------------------------------------------------------------- */

#define ORBI_NX_CLASS L"OrbiNXHiddenWindow"

static HWND      g_hwnd;
static UINT_PTR  g_timer;
static HINSTANCE g_module;
static int       g_started;
static int       g_apiReady;

static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
        case WM_TIMER:
            if (wp == 1)
            {
                tick();
                return 0;
            }
            break;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int createTimerWindow(void)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndProc;
    wc.hInstance = g_module;
    wc.lpszClassName = ORBI_NX_CLASS;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        logLine("RegisterClassExW failed err=%lu", GetLastError());
        return 0;
    }

    g_hwnd = CreateWindowExW(0, ORBI_NX_CLASS, L"OrbiNX", 0, 0, 0, 0, 0,
                             HWND_MESSAGE, NULL, g_module, NULL);
    if (!g_hwnd)
    {
        logLine("CreateWindowExW failed err=%lu", GetLastError());
        return 0;
    }

    g_timer = SetTimer(g_hwnd, 1, (UINT)g_cfg.pollMs, NULL);
    if (!g_timer)
    {
        logLine("SetTimer failed err=%lu", GetLastError());
        return 0;
    }
    logLine("timer window created hwnd=%p timer=%llu poll=%dms", g_hwnd, (unsigned long long)g_timer, g_cfg.pollMs);
    return 1;
}

static void destroyTimerWindow(void)
{
    if (g_hwnd)
    {
        if (g_timer)
            KillTimer(g_hwnd, 1);
        g_timer = 0;
        DestroyWindow(g_hwnd);
        g_hwnd = NULL;
    }
}

static void logStartup(void)
{
    wchar_t pathW[MAX_PATH] = {0};
    GetModuleFileNameW(g_module, pathW, MAX_PATH);
    char pathA[MAX_PATH * 2] = {0};
    WideCharToMultiByte(CP_UTF8, 0, pathW, -1, pathA, sizeof(pathA), NULL, NULL);
    logLine("module=%s pid=%lu", pathA, (unsigned long)GetCurrentProcessId());
    logLine("tuning: gain=%.3f rot=%.3f rad/s pan=%.3f screen/s zoom=%.3f/s deadzone=%.4f panBase=%.2f "
            "sign=[%d %d %d %d %d %d] poll=%dms state=%s",
            g_cfg.gain, g_cfg.rotationSpeed, g_cfg.panSpeed, g_cfg.zoomSpeed, g_cfg.deadzone, g_cfg.panBase,
            g_cfg.sign[0], g_cfg.sign[1], g_cfg.sign[2], g_cfg.sign[3], g_cfg.sign[4], g_cfg.sign[5],
            g_cfg.pollMs, g_cfg.stateName);
}

__declspec(dllexport) void __cdecl ufsta(char* param, int* returnCode, int rlen)
{
    (void)param;
    (void)rlen;
    if (returnCode)
        *returnCode = 0;
    if (g_started)
        return;

    g_started = 1;
    QueryPerformanceFrequency(&g_qpcFreq);
    tuningDefaults(&g_cfg);
    logOpen();
    logStartup();
    loadConfig();
    g_lastConfigRead = nowSeconds();
    logLine("config loaded: gain=%.3f rot=%.3f pan=%.3f zoom=%.3f sign=[%d %d %d %d %d %d] state=%s verbose=%d",
            g_cfg.gain, g_cfg.rotationSpeed, g_cfg.panSpeed, g_cfg.zoomSpeed,
            g_cfg.sign[0], g_cfg.sign[1], g_cfg.sign[2], g_cfg.sign[3], g_cfg.sign[4], g_cfg.sign[5],
            g_cfg.stateName, g_cfg.verbose);

    g_apiReady = apiLoad();
    if (!g_apiReady)
    {
        logLine("NX API unavailable; plugin is idle");
        return;
    }
    if (!createTimerWindow())
        return;
}

__declspec(dllexport) int __cdecl ufusr_ask_unload(void)
{
    logLine("ufusr_ask_unload -> UG_TERMINATE");
    destroyTimerWindow();
    closeShared();
    if (g_log)
    {
        logLine("==== OrbiNX unloaded ====");
        fclose(g_log);
        g_log = NULL;
    }
    g_started = 0;
    return 3; /* UF_UNLOAD_UG_TERMINATE */
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_module = inst;
        DisableThreadLibraryCalls(inst);
    }
    return TRUE;
}
