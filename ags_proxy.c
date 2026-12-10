/*
 * amd_ags_x64.dll proxy for Anno 117 under CrossOver/D3DMetal.
 *
 * All AGS exports are forwarded to amd_ags_orig.dll (see ags_proxy.def), except
 * agsInitialize, which is wrapped to start the helper thread.
 *
 * When the DLL loads (before the game's own code runs) it hooks the DXGI factory functions so
 * that every factory redirects
 *   IDXGIFactory2::CreateSwapChainForComposition  ->  CreateSwapChainForHwnd
 * D3DMetal does not support composition swapchains; the game uses them only.
 *
 * The helper thread keeps the mouse pointer inside the game window while the game has focus,
 * and clicks OK on the game's "Outdated graphics driver!" warning.
 *
 * Environment switches (set in the bottle's cxbottle.conf [EnvironmentVariables]):
 *   ANNO_SHIM_DEBUG=1   also log Present/ResizeBuffers calls (adds a hook on every frame)
 *   ANNO_SHIM_NOCLIP=1  don't confine the mouse pointer
 *   ANNO_SHIM_KEEPDIALOG=1  leave the driver warning for the user to click
 *   ANNO_SHIM_HDR=1     give the game window to the HDR swapchain instead of the SDR one
 *
 * Log: C:\windows\temp\ags_shim_own.log (reset when it grows past 1 MB)
 */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>
#include <dxgi1_2.h>

static BOOL env_on(const char *name) { const char *v = getenv(name); return v && *v == '1'; }

/* ---------- logging ---------- */
#define LOG_PATH "C:\\windows\\temp\\ags_shim_own.log"
static CRITICAL_SECTION g_logcs;

static void log_rotate(void)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExA(LOG_PATH, GetFileExInfoStandard, &a) && (a.nFileSizeHigh || a.nFileSizeLow > 1024 * 1024))
        DeleteFileA(LOG_PATH);
}

static void slog(const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    SYSTEMTIME t;
    int n, m;
    GetLocalTime(&t);
    n = snprintf(buf, sizeof buf, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_start(ap, fmt);
    m = vsnprintf(buf + n, sizeof buf - n, fmt, ap);
    va_end(ap);
    if (m > 0) n += m;                                  /* m < 0: formatting error, log the timestamp only */
    if (n > (int)sizeof buf - 3) n = sizeof buf - 3;    /* truncated: keep room for CRLF */
    buf[n++] = '\r'; buf[n++] = '\n';
    EnterCriticalSection(&g_logcs);
    HANDLE h = CreateFileA(LOG_PATH, FILE_APPEND_DATA,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w;
        WriteFile(h, buf, n, &w, NULL);
        CloseHandle(h);
    }
    LeaveCriticalSection(&g_logcs);
}

/* ---------- original AGS ---------- */
typedef int (__cdecl *PFN_agsInitialize)(int, const void *, void **, void *);
static HMODULE g_orig, g_self;

/* Load the original AGS from this DLL's own folder by full path, never via the DLL search order. */
static HMODULE load_original(void)
{
    WCHAR path[MAX_PATH];
    static const WCHAR name[] = L"amd_ags_orig.dll";
    DWORD n = GetModuleFileNameW(g_self, path, MAX_PATH);
    WCHAR *slash;
    if (!n || n >= MAX_PATH || !(slash = wcsrchr(path, L'\\'))) return NULL;
    if ((size_t)(slash + 1 - path) + sizeof name / sizeof name[0] > MAX_PATH) return NULL;
    memcpy(slash + 1, name, sizeof name);
    return LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
}

static FARPROC orig_proc(const char *name)
{
    if (!g_orig) g_orig = load_original();
    if (!g_orig) { slog("ERROR: cannot load amd_ags_orig.dll (%lu)", GetLastError()); return NULL; }
    return GetProcAddress(g_orig, name);
}

/* ---------- window lookup ---------- */
struct find_ctx { DWORD pid; HWND best; LONG best_area; BOOL want_visible; };

static BOOL CALLBACK enum_cb(HWND hwnd, LPARAM lp)
{
    struct find_ctx *c = (struct find_ctx *)lp;
    DWORD pid = 0;
    RECT r;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != c->pid) return TRUE;
    if (c->want_visible && !IsWindowVisible(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER)) return TRUE;
    if (!GetClientRect(hwnd, &r)) return TRUE;
    LONG area = (r.right - r.left) * (r.bottom - r.top);
    if (area > c->best_area) { c->best_area = area; c->best = hwnd; }
    return TRUE;
}

static HWND find_game_window(void)
{
    struct find_ctx c = { GetCurrentProcessId(), NULL, -1, TRUE };
    EnumWindows(enum_cb, (LPARAM)&c);
    if (!c.best) { c.want_visible = FALSE; c.best_area = -1; EnumWindows(enum_cb, (LPARAM)&c); }
    return c.best;
}

/* ---------- the hook ---------- */
typedef HRESULT (STDMETHODCALLTYPE *PFN_CSCFC)(IDXGIFactory2 *, IUnknown *, const DXGI_SWAP_CHAIN_DESC1 *,
                                                IDXGIOutput *, IDXGISwapChain1 **);
static PFN_CSCFC g_orig_cscfc;
static volatile LONG g_hooked;

static void patch_swapchain(IDXGISwapChain1 *sc, int fmt, HWND hwnd);
static void **make_vt_copy(void **src);
static void vt_seal(void **copy);
static CRITICAL_SECTION g_vtcs;

/* Only one swapchain may own the game window; extra ones (HDR probes) get hidden windows. */
static volatile HWND g_window_owner_hwnd;   /* read by the helper thread */
static BOOL is_sdr_format(int fmt) { return fmt == DXGI_FORMAT_R8G8B8A8_UNORM || fmt == DXGI_FORMAT_B8G8R8A8_UNORM ||
                                            fmt == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || fmt == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB; }
static HWND make_dummy_window(void)
{
    static ATOM cls;
    if (!cls) {
        WNDCLASSA wc = {0};
        wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "AgsShimDummy";
        cls = RegisterClassA(&wc);
    }
    return CreateWindowExA(0, "AgsShimDummy", "", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, NULL, NULL, GetModuleHandleA(NULL), NULL);
}

static HRESULT STDMETHODCALLTYPE hk_CreateSwapChainForComposition(IDXGIFactory2 *This, IUnknown *dev,
        const DXGI_SWAP_CHAIN_DESC1 *desc, IDXGIOutput *restrict_out, IDXGISwapChain1 **out)
{
    DXGI_SWAP_CHAIN_DESC1 d;
    HRESULT hr;
    HWND hwnd = find_game_window();
    BOOL want_this = env_on("ANNO_SHIM_HDR") ? !is_sdr_format(desc ? desc->Format : 0)
                                             : is_sdr_format(desc ? desc->Format : 0);
    if (hwnd && desc && !(want_this && !g_window_owner_hwnd)) {
        HWND dummy = make_dummy_window();
        slog("  (format %d not chosen for game window -> dummy hwnd %p)", desc->Format, (void *)dummy);
        if (dummy) hwnd = dummy;
    } else if (hwnd) {
        g_window_owner_hwnd = hwnd;
    }

    if (!desc) return DXGI_ERROR_INVALID_CALL;
    d = *desc;
    slog("CreateSwapChainForComposition hit: %ux%u fmt=%d buffers=%u swapeffect=%d scaling=%d alpha=%d flags=0x%x -> hwnd=%p",
         d.Width, d.Height, d.Format, d.BufferCount, d.SwapEffect, d.Scaling, d.AlphaMode, d.Flags, (void *)hwnd);
    if (!hwnd) {
        slog("  no window found, calling original");
        return g_orig_cscfc(This, dev, desc, restrict_out, out);
    }

    d.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    d.Scaling = DXGI_SCALING_STRETCH;
    hr = IDXGIFactory2_CreateSwapChainForHwnd(This, dev, hwnd, &d, NULL, restrict_out, out);
    slog("  CreateSwapChainForHwnd (STRETCH) -> 0x%08lx", hr);
    if (FAILED(hr)) {
        d.Scaling = DXGI_SCALING_NONE;
        hr = IDXGIFactory2_CreateSwapChainForHwnd(This, dev, hwnd, &d, NULL, restrict_out, out);
        slog("  CreateSwapChainForHwnd (NONE) -> 0x%08lx", hr);
    }
    if (FAILED(hr)) {
        hr = g_orig_cscfc(This, dev, desc, restrict_out, out);
        slog("  original CreateSwapChainForComposition -> 0x%08lx", hr);
    }
    if (SUCCEEDED(hr) && out && *out && env_on("ANNO_SHIM_DEBUG")) patch_swapchain(*out, d.Format, hwnd);
    return hr;
}

/* ---------- swapchain diagnostics (Present / ResizeBuffers), only with ANNO_SHIM_DEBUG=1 ---------- */
#define SC_SLOT_PRESENT 8
#define SC_SLOT_RESIZE  13
#define SC_SLOT_PRESENT1 22
#define MAX_SC 16
static struct { void *sc; int fmt; HWND hwnd; LONG presents; } g_sc[MAX_SC];
static int g_nsc;
static void **g_sc_src_vt, **g_sc_copy_vt;
typedef HRESULT (STDMETHODCALLTYPE *PFN_Present)(IDXGISwapChain1 *, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_Present1)(IDXGISwapChain1 *, UINT, UINT, const DXGI_PRESENT_PARAMETERS *);
typedef HRESULT (STDMETHODCALLTYPE *PFN_Resize)(IDXGISwapChain1 *, UINT, UINT, UINT, DXGI_FORMAT, UINT);
static PFN_Present o_Present; static PFN_Present1 o_Present1; static PFN_Resize o_Resize;

static int sc_index(void *sc) { int i; for (i = 0; i < g_nsc; i++) if (g_sc[i].sc == sc) return i; return -1; }

static void note_present(IDXGISwapChain1 *This, const char *what, HRESULT hr)
{
    int i = sc_index(This);
    LONG n = i >= 0 ? InterlockedIncrement(&g_sc[i].presents) : -1;
    if (n <= 5 || n == 60 || n == 600 || FAILED(hr))
        slog("%s sc=%p fmt=%d hwnd=%p #%ld -> 0x%08lx", what, (void *)This, i >= 0 ? g_sc[i].fmt : -1,
             i >= 0 ? (void *)g_sc[i].hwnd : NULL, n, hr);
}
static HRESULT STDMETHODCALLTYPE hk_Present(IDXGISwapChain1 *This, UINT si, UINT fl)
{ HRESULT hr = o_Present(This, si, fl); note_present(This, "Present", hr); return hr; }
static HRESULT STDMETHODCALLTYPE hk_Present1(IDXGISwapChain1 *This, UINT si, UINT fl, const DXGI_PRESENT_PARAMETERS *p)
{ HRESULT hr = o_Present1(This, si, fl, p); note_present(This, "Present1", hr); return hr; }
static HRESULT STDMETHODCALLTYPE hk_Resize(IDXGISwapChain1 *This, UINT n, UINT w, UINT h, DXGI_FORMAT f, UINT fl)
{
    HRESULT hr = o_Resize(This, n, w, h, f, fl);
    int i = sc_index(This);
    slog("ResizeBuffers sc=%p fmt=%d -> %ux%u newfmt=%d flags=0x%x -> 0x%08lx", (void *)This,
         i >= 0 ? g_sc[i].fmt : -1, w, h, f, fl, hr);
    return hr;
}

static void patch_swapchain(IDXGISwapChain1 *sc, int fmt, HWND hwnd)
{
    void **vt = *(void ***)sc;
    EnterCriticalSection(&g_vtcs);
    if (g_nsc < MAX_SC) { g_sc[g_nsc].sc = sc; g_sc[g_nsc].fmt = fmt; g_sc[g_nsc].hwnd = hwnd; g_sc[g_nsc].presents = 0; g_nsc++; }
    if (!g_sc_copy_vt) {
        g_sc_src_vt = vt;
        if ((g_sc_copy_vt = make_vt_copy(vt))) {
            o_Present = (PFN_Present)vt[SC_SLOT_PRESENT];
            o_Resize = (PFN_Resize)vt[SC_SLOT_RESIZE];
            o_Present1 = (PFN_Present1)vt[SC_SLOT_PRESENT1];
            g_sc_copy_vt[SC_SLOT_PRESENT] = (void *)hk_Present;
            g_sc_copy_vt[SC_SLOT_RESIZE] = (void *)hk_Resize;
            g_sc_copy_vt[SC_SLOT_PRESENT1] = (void *)hk_Present1;
            vt_seal(g_sc_copy_vt);
        }
    }
    if (g_sc_copy_vt && vt == g_sc_src_vt) *(void ***)sc = g_sc_copy_vt;
    else if (vt != g_sc_copy_vt) slog("WARN: swapchain %p has other vtable %p", (void *)sc, (void *)vt);
    LeaveCriticalSection(&g_vtcs);
}

/*
 * D3DMetal's vtables live in macOS-side memory that Wine's VirtualProtect cannot
 * change. Instead, every factory the game creates gets a private copy of its
 * vtable (in Windows memory) with the CreateSwapChainForComposition slot replaced.
 */
#define VT_PRE  4     /* entries before vtbl[0] (offset-to-top / RTTI) */
#define VT_LEN  252   /* entries copied from vtbl[0] */
#define SLOT_CSCFC 24
#define MAX_VT 8
static struct { void **src; void **copy; } g_vts[MAX_VT];
static int g_nvts;

static void **make_vt_copy(void **src)
{
    void **blk = VirtualAlloc(NULL, (VT_PRE + VT_LEN) * sizeof(void *), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    int i;
    if (!blk) return NULL;
    for (i = -VT_PRE; i < VT_LEN; i++) {
        if (IsBadReadPtr(&src[i], sizeof(void *))) break;
        blk[VT_PRE + i] = src[i];
    }
    return blk + VT_PRE;
}

/* Make a patched vtable copy read-only, so nothing can change it by accident later. */
static void vt_seal(void **copy)
{
    DWORD old;
    if (!VirtualProtect(copy - VT_PRE, (VT_PRE + VT_LEN) * sizeof(void *), PAGE_READONLY, &old))
        slog("WARN: could not make vtable copy %p read-only (%lu)", (void *)copy, GetLastError());
}

static void patch_factory(IUnknown *unk, const char *who)
{
    IDXGIFactory2 *f = NULL;
    void **vt, **copy = NULL;
    int i;
    if (!unk || FAILED(IUnknown_QueryInterface(unk, &IID_IDXGIFactory2, (void **)&f)) || !f) {
        slog("%s: object has no IDXGIFactory2", who); return;
    }
    EnterCriticalSection(&g_vtcs);
    vt = (void **)f->lpVtbl;
    for (i = 0; i < g_nvts; i++) {
        if (g_vts[i].copy == vt) { LeaveCriticalSection(&g_vtcs); IDXGIFactory2_Release(f); return; }
        if (g_vts[i].src == vt) copy = g_vts[i].copy;
    }
    if (!copy && g_nvts < MAX_VT && (copy = make_vt_copy(vt))) {
        if (!g_orig_cscfc) g_orig_cscfc = (PFN_CSCFC)vt[SLOT_CSCFC];
        else if ((void *)g_orig_cscfc != vt[SLOT_CSCFC]) slog("WARN: different CSCFC impl %p", vt[SLOT_CSCFC]);
        copy[SLOT_CSCFC] = (void *)hk_CreateSwapChainForComposition;
        vt_seal(copy);
        g_vts[g_nvts].src = vt; g_vts[g_nvts].copy = copy; g_nvts++;
        slog("%s: new vtable %p copied -> %p", who, (void *)vt, (void *)copy);
    }
    if (copy) {
        *(void ***)f = copy;   /* object memory is ordinary writable heap */
        g_hooked = 1;
        slog("%s: factory %p patched", who, (void *)f);
    }
    LeaveCriticalSection(&g_vtcs);
    IDXGIFactory2_Release(f);
}

typedef HRESULT (WINAPI *PFN_CF)(REFIID, void **);
typedef HRESULT (WINAPI *PFN_CF2)(UINT, REFIID, void **);
static PFN_CF o_CF, o_CF1;
static PFN_CF2 o_CF2;

static HRESULT WINAPI my_CF(REFIID r, void **pp)
{ HRESULT hr = o_CF(r, pp); if (SUCCEEDED(hr) && pp) patch_factory(*pp, "CreateDXGIFactory"); return hr; }
static HRESULT WINAPI my_CF1(REFIID r, void **pp)
{ HRESULT hr = o_CF1(r, pp); if (SUCCEEDED(hr) && pp) patch_factory(*pp, "CreateDXGIFactory1"); return hr; }
static HRESULT WINAPI my_CF2(UINT fl, REFIID r, void **pp)
{ HRESULT hr = o_CF2(fl, r, pp); if (SUCCEEDED(hr) && pp) patch_factory(*pp, "CreateDXGIFactory2"); return hr; }

static BOOL write_ptr(void *dst, const void *src, SIZE_T n)
{
    DWORD old;
    if (!VirtualProtect(dst, n, PAGE_READWRITE, &old)) return FALSE;
    memcpy(dst, src, n);
    VirtualProtect(dst, n, old, &old);
    return TRUE;
}

/* Patch the game exe's import table entries for dxgi.dll */
static void hook_iat(HMODULE mod, const char *modname)
{
    BYTE *base = (BYTE *)mod;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *imp;
    if (!dd->VirtualAddress) return;
    for (imp = (IMAGE_IMPORT_DESCRIPTOR *)(base + dd->VirtualAddress); imp->Name; imp++) {
        IMAGE_THUNK_DATA *t;
        if (lstrcmpiA((char *)(base + imp->Name), "dxgi.dll")) continue;
        for (t = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk); t->u1.Function; t++) {
            void *cur = (void *)t->u1.Function, *rep = NULL;
            if (cur == (void *)o_CF) rep = (void *)my_CF;
            else if (cur == (void *)o_CF1) rep = (void *)my_CF1;
            else if (cur == (void *)o_CF2) rep = (void *)my_CF2;
            if (rep) slog("IAT %s: %p -> %p %s", modname, cur, rep,
                          write_ptr(&t->u1.Function, &rep, sizeof rep) ? "ok" : "FAILED");
        }
    }
}

/* Patch dxgi.dll's export table so later GetProcAddress callers (e.g. Streamline) get ours too.
 * Export entries are 32-bit offsets from dxgi.dll's base, so each one points at a small jump
 * stub that must sit within 2 GB above dxgi.dll. */
static void *alloc_near(BYTE *base, SIZE_T size)
{
    MEMORY_BASIC_INFORMATION mbi;
    BYTE *p = base;
    while (p < base + 0x7ff00000) {
        if (!VirtualQuery(p, &mbi, sizeof mbi)) break;
        if (mbi.State == MEM_FREE) {
            BYTE *a = (BYTE *)(((ULONG_PTR)mbi.BaseAddress + 0xffff) & ~(ULONG_PTR)0xffff);
            void *r = VirtualAlloc(a, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (r) return r;
        }
        p = (BYTE *)mbi.BaseAddress + mbi.RegionSize;
    }
    return NULL;
}

static void hook_eat(HMODULE dxgi)
{
    BYTE *base = (BYTE *)dxgi;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    IMAGE_EXPORT_DIRECTORY *ex;
    DWORD *names, *funcs; WORD *ords;
    struct { DWORD *slot; DWORD rva; const char *name; } todo[3];
    int ntodo = 0, k;
    BYTE *page, *tramp;
    DWORD i, old;
    if (!dd->VirtualAddress) return;
    ex = (IMAGE_EXPORT_DIRECTORY *)(base + dd->VirtualAddress);
    names = (DWORD *)(base + ex->AddressOfNames);
    funcs = (DWORD *)(base + ex->AddressOfFunctions);
    ords  = (WORD *)(base + ex->AddressOfNameOrdinals);
    page = tramp = alloc_near(base, 4096);
    if (!page) { slog("EAT: no trampoline memory near dxgi"); return; }

    /* 1. write the jump stubs while the page is writable: mov rax, imm64 ; jmp rax */
    for (i = 0; i < ex->NumberOfNames && ntodo < 3; i++) {
        const char *n = (const char *)(base + names[i]);
        void *target = NULL;
        if (!strcmp(n, "CreateDXGIFactory")) target = (void *)my_CF;
        else if (!strcmp(n, "CreateDXGIFactory1")) target = (void *)my_CF1;
        else if (!strcmp(n, "CreateDXGIFactory2")) target = (void *)my_CF2;
        if (!target) continue;
        tramp[0] = 0x48; tramp[1] = 0xB8; memcpy(tramp + 2, &target, 8); tramp[10] = 0xFF; tramp[11] = 0xE0;
        todo[ntodo].slot = &funcs[ords[i]];
        todo[ntodo].rva = (DWORD)(tramp - base);
        todo[ntodo].name = n;
        ntodo++;
        tramp += 16;
    }
    /* 2. switch the page from writable to execute+read before anything can jump into it */
    if (!VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &old)) {
        slog("EAT: cannot make trampolines executable (%lu)", GetLastError());
        VirtualFree(page, 0, MEM_RELEASE);
        return;
    }
    FlushInstructionCache(GetCurrentProcess(), page, 4096);
    /* 3. only now point the export entries at the stubs */
    for (k = 0; k < ntodo; k++)
        slog("EAT %s -> %s", todo[k].name, write_ptr(todo[k].slot, &todo[k].rva, sizeof todo[k].rva) ? "ok" : "FAILED");
}

static void install_hook(void)
{
    HMODULE dxgi;
    if (InterlockedExchange(&g_hooked, 2)) return;
    dxgi = LoadLibraryA("dxgi.dll");
    if (!dxgi) { slog("ERROR: dxgi.dll not loadable"); return; }
    o_CF  = (PFN_CF)GetProcAddress(dxgi, "CreateDXGIFactory");
    o_CF1 = (PFN_CF)GetProcAddress(dxgi, "CreateDXGIFactory1");
    o_CF2 = (PFN_CF2)GetProcAddress(dxgi, "CreateDXGIFactory2");
    slog("dxgi=%p CF=%p CF1=%p CF2=%p", (void *)dxgi, (void *)o_CF, (void *)o_CF1, (void *)o_CF2);
    hook_iat(GetModuleHandleA(NULL), "exe");
    hook_eat(dxgi);
}

/* ---------- background thread: driver warning + mouse confinement ---------- */

/* D3DMetal reports an NVIDIA driver the game considers outdated, so the game shows a modal
 * "Outdated graphics driver!" dialog before its first frame and waits for OK. Click it for the user. */
static BOOL dismiss_driver_warning(void)
{
    HWND dlg = FindWindowA(NULL, "Outdated graphics driver!");
    DWORD pid = 0;
    if (!dlg) return FALSE;
    GetWindowThreadProcessId(dlg, &pid);
    if (pid != GetCurrentProcessId()) return FALSE;
    PostMessageA(dlg, WM_USER + 102 /* TDM_CLICK_BUTTON */, IDOK, 0);   /* task dialog */
    PostMessageA(dlg, WM_COMMAND, IDOK, 0);                             /* classic dialog */
    slog("dismissed the 'Outdated graphics driver' dialog");
    return TRUE;
}

/* The game runs as a borderless window below the MacBook notch; without confinement, moving the
 * pointer to the top edge leaves the window and reveals the macOS menu bar. */
static DWORD WINAPI helper_thread(LPVOID unused)
{
    BOOL clipped = FALSE, clip = !env_on("ANNO_SHIM_NOCLIP");
    BOOL watch_dialog = !env_on("ANNO_SHIM_KEEPDIALOG");
    RECT last = {0};
    (void)unused;
    if (!clip) slog("cursor clipping disabled by ANNO_SHIM_NOCLIP");
    for (;;) {
        HWND hwnd = g_window_owner_hwnd;
        /* the dialog appears before the game creates its swapchain, so stop looking once it has */
        if (watch_dialog) {
            if (hwnd) watch_dialog = FALSE;
            else if (dismiss_driver_warning()) watch_dialog = FALSE;
        }
        if (!clip) { if (!watch_dialog) break; Sleep(250); continue; }
        if (hwnd && GetForegroundWindow() == hwnd && !IsIconic(hwnd)) {
            RECT r; POINT tl = {0, 0}, br;
            if (GetClientRect(hwnd, &r) && r.right > 0 && r.bottom > 0) {
                br.x = r.right; br.y = r.bottom;
                ClientToScreen(hwnd, &tl); ClientToScreen(hwnd, &br);
                r.left = tl.x; r.top = tl.y; r.right = br.x; r.bottom = br.y;
                RECT cur;
                /* re-checked regularly because Wine or the game may reset it; ClipCursor is only
                 * called when the area differs, which saves repeated calls into Wine and its Mac driver */
                if (!GetClipCursor(&cur) || memcmp(&cur, &r, sizeof r)) ClipCursor(&r);
                if (!clipped || memcmp(&r, &last, sizeof r)) {
                    slog("cursor clipped to %ld,%ld-%ld,%ld", r.left, r.top, r.right, r.bottom);
                    last = r;
                }
                clipped = TRUE;
            }
        } else if (clipped) {
            ClipCursor(NULL);
            clipped = FALSE;
            slog("cursor released (focus left the game)");
        }
        Sleep(250);
    }
    return 0;
}

static void start_helper_thread(void)
{
    HANDLE t = CreateThread(NULL, 0, helper_thread, NULL, 0, NULL);
    if (t) CloseHandle(t);
}

/* ---------- wrapped export ---------- */
__declspec(dllexport) int __cdecl agsInitialize(int ver, const void *cfg, void **ctx, void *gpuinfo)
{
    PFN_agsInitialize p = (PFN_agsInitialize)orig_proc("agsInitialize");
    int rc = p ? p(ver, cfg, ctx, gpuinfo) : -1;
    slog("agsInitialize(ver=0x%x) -> %d", ver, rc);
    start_helper_thread();   /* only the real game process calls agsInitialize */
    return rc;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_logcs);
        InitializeCriticalSection(&g_vtcs);
        log_rotate();
        slog("---- ags proxy loaded (pid %lu) ----", GetCurrentProcessId());
        /* Before any game code runs: the exe's imports are resolved but its entry point hasn't run. */
        install_hook();
    }
    return TRUE;
}
