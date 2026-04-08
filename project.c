/*
 ============================================================
  AutoTyper Pro v2 — Windows (Pure C, All Bugs Fixed)

  Fixes in this version:
    [1] Modern Vista-style folder picker (same look as file picker)
    [2] ALL file types detected in folder mode (no filter)
    [3] Larger, clean UI — speed/time boxes fully readable
    [4] VS Code files named exactly as source — no wrong names
    [5] No duplicate file creation — each file typed exactly once
    [6] VS Code focused automatically — no manual clicking needed
    [7] Proper error dialogs and status feedback
    [8] AttachThreadInput for reliable window focus stealing

  Compile (MinGW / MSYS2):
    gcc AutoTyperPro.c -o AutoTyperPro.exe -mwindows ^
        -luser32 -lcomdlg32 -lcomctl32 -lshell32 -lshlwapi -lole32

  Compile (MSVC Developer Prompt):
    cl AutoTyperPro.c /DUNICODE /D_UNICODE /O2 ^
       /link user32.lib comdlg32.lib comctl32.lib ^
             shell32.lib shlwapi.lib ole32.lib /subsystem:windows
 ============================================================*/

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT  0x0600
#define _WIN32_IE     0x0600
#define COBJMACROS
#define _CRT_SECURE_NO_WARNINGS

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdarg.h>

/* ── Inline GUIDs (no -luuid needed) ────────────────────── */
static const CLSID CLS_FileOpenDialog =
    {0xDC1C5A9C,0xE88A,0x4dde,{0xA5,0xA1,0x60,0xF8,0x2A,0x20,0xAE,0xF7}};
static const IID IID_FileOpenDialog =
    {0xD57C7288,0xD4AD,0x4768,{0xBE,0x02,0x9D,0x96,0x95,0x32,0xD9,0x60}};
static const IID IID_ShellItem =
    {0x43826D1E,0xE718,0x42EE,{0xBC,0x55,0xA1,0xE2,0x61,0xC3,0x7B,0xFE}};

/* ── Control IDs ─────────────────────────────────────────── */
#define ID_RADIO_FILE       201
#define ID_RADIO_FOLDER     202
#define ID_BTN_BROWSE_SRC   203
#define ID_BTN_BROWSE_OUT   204
#define ID_BTN_START        205
#define ID_BTN_STOP         206
#define ID_EDIT_WPM         207
#define ID_SPIN_WPM         208
#define ID_CHECK_VSCODE     209
#define ID_CHECK_RECURSE    210
#define ID_EDIT_PREVIEW     211
#define ID_LIST_QUEUE       212
#define ID_EDIT_LOG         213
#define ID_PROGRESS_FILE    214
#define ID_PROGRESS_CHAR    215
#define ID_TIMER_COUNTDOWN  1
#define SID_SRC_PATH        301
#define SID_OUT_PATH        302
#define SID_DELAY_BOX       303
#define SID_EST_BOX         304
#define SID_STATUS          305
#define SID_FILE_PROG       306
#define SID_CHAR_PROG       307

/* ── Thread messages ─────────────────────────────────────── */
#define WM_CHAR_PROG   (WM_USER+10)
#define WM_FILE_PROG   (WM_USER+11)
#define WM_SET_STATUS  (WM_USER+12)
#define WM_APPEND_LOG  (WM_USER+13)
#define WM_ALL_DONE    (WM_USER+14)

/* ── Colors ──────────────────────────────────────────────── */
#define C_BG       RGB(14, 14, 20)
#define C_CARD     RGB(24, 24, 34)
#define C_CARD2    RGB(20, 20, 28)
#define C_BORDER   RGB(44, 44, 60)
#define C_ACCENT   RGB(108, 84, 255)
#define C_GREEN    RGB( 52,210,120)
#define C_TEXT     RGB(218,210,230)
#define C_SUB      RGB(130,124,148)
#define C_DIM      RGB( 72, 68, 88)
#define C_MONO     RGB( 12, 12, 18)
#define C_HIBOX    RGB( 28, 26, 42)  /* speed/time info box */

#ifndef max
#define max(a,b) ((a)>(b)?(a):(b))
#endif
#ifndef min
#define min(a,b) ((a)<(b)?(a):(b))
#endif

/* ── File entry ──────────────────────────────────────────── */
typedef struct {
    wchar_t src [MAX_PATH];  /* full source path  */
    wchar_t out [MAX_PATH];  /* full output path  */
    wchar_t name[MAX_PATH];  /* relative display  */
} FileEntry;

/* ── App state ───────────────────────────────────────────── */
typedef struct {
    HWND hWnd;
    HINSTANCE hInst;

    /* controls */
    HWND hRadioFile, hRadioFolder;
    HWND hBtnBrowseSrc, hBtnBrowseOut;
    HWND hStaticSrc,    hStaticOut;
    HWND hCheckVSCode,  hCheckRecurse;
    HWND hEditWPM,      hSpinWPM;
    HWND hStaticDelay,  hStaticEst;
    HWND hEditPreview,  hListQueue;
    HWND hProgFile,     hProgChar;
    HWND hStaticFileProg, hStaticCharProg;
    HWND hStaticStatus;
    HWND hBtnStart,     hBtnStop;
    HWND hEditLog;

    /* fonts */
    HFONT hFTitle, hFBold, hFUI, hFInfo, hFMono, hFSmall;

    /* brushes */
    HBRUSH hBrBg, hBrCard, hBrMono, hBrHiBox;

    /* app data */
    int     mode;          /* 0=file, 1=folder */
    wchar_t srcPath[MAX_PATH];
    wchar_t outPath[MAX_PATH];
    int     useVSCode, recurse;

    FileEntry *queue;
    int        qCount, qAlloc;
    long long  totalChars;

    /* typing state */
    volatile LONG typing;
    int           wpm, delayMs, countdown;
} App;

static App G;

/* ════════════════════════════════════════════════════════════
   Speed / time helpers
════════════════════════════════════════════════════════════ */
static int WpmToMs(int wpm) {
    int d;
    if (wpm < 1) wpm = 1;
    d = 60000 / (wpm * 5);
    return d < 1 ? 1 : d;
}

static void FormatTime(long long chars, int ms,
                       wchar_t *buf, int cch) {
    long long s, h, m;
    if (chars <= 0 || ms <= 0) { wcscpy(buf, L"—"); return; }
    s = chars * ms / 1000LL;
    h = s / 3600; m = (s % 3600) / 60; s = s % 60;
    if      (h > 0) _snwprintf(buf, cch, L"%lldh %lldm %llds", h, m, s);
    else if (m > 0) _snwprintf(buf, cch, L"%lldm %llds", m, s);
    else            _snwprintf(buf, cch, L"%llds", s);
}

static void RefreshSpeedUI(void) {
    wchar_t buf[32], tmp[96], est[48];
    GetWindowTextW(G.hEditWPM, buf, 16);
    G.wpm     = max(1, _wtoi(buf));
    G.delayMs = WpmToMs(G.wpm);
    _snwprintf(tmp, 96, L"%d ms / keystroke", G.delayMs);
    SetWindowTextW(G.hStaticDelay, tmp);
    FormatTime(G.totalChars, G.delayMs, est, 48);
    _snwprintf(tmp, 96, L"Est. time:  %ls", est);
    SetWindowTextW(G.hStaticEst, tmp);
}

/* ════════════════════════════════════════════════════════════
   Queue management
════════════════════════════════════════════════════════════ */
static void QueueClear(void) {
    free(G.queue);
    G.queue = NULL; G.qCount = G.qAlloc = 0; G.totalChars = 0;
    SendMessage(G.hListQueue, LB_RESETCONTENT, 0, 0);
}

static void QueueAdd(const wchar_t *src, const wchar_t *out,
                     const wchar_t *name) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    FileEntry *fe;
    if (G.qCount >= G.qAlloc) {
        int n = G.qAlloc ? G.qAlloc*2 : 32;
        FileEntry *t = (FileEntry*)realloc(G.queue, n*sizeof(FileEntry));
        if (!t) return;
        G.queue = t; G.qAlloc = n;
    }
    fe = &G.queue[G.qCount];
    wcscpy(fe->src, src); wcscpy(fe->out, out); wcscpy(fe->name, name);
    if (GetFileAttributesExW(src, GetFileExInfoStandard, &fa))
        G.totalChars += (long long)fa.nFileSizeLow;
    G.qCount++;
}

/* Scan all files in a directory — NO file type filter, accepts everything */
static void ScanDir(const wchar_t *base, const wchar_t *rel,
                    const wchar_t *outBase, BOOL recurse) {
    wchar_t  pat[MAX_PATH], relPath[MAX_PATH], fullSrc[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE   h;

    if (rel[0]) _snwprintf(pat, MAX_PATH, L"%ls\\%ls\\*", base, rel);
    else        _snwprintf(pat, MAX_PATH, L"%ls\\*", base);

    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName,L".") || !wcscmp(fd.cFileName,L".."))
            continue;
        if (rel[0]) _snwprintf(relPath,MAX_PATH,L"%ls\\%ls",rel,fd.cFileName);
        else        wcscpy(relPath, fd.cFileName);
        _snwprintf(fullSrc,MAX_PATH,L"%ls\\%ls",base,relPath);

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (recurse) ScanDir(base, relPath, outBase, TRUE);
        } else {
            wchar_t fullOut[MAX_PATH];
            fullOut[0] = L'\0';
            if (outBase[0])
                _snwprintf(fullOut,MAX_PATH,L"%ls\\%ls",outBase,relPath);
            QueueAdd(fullSrc, fullOut, relPath);
            SendMessage(G.hListQueue, LB_ADDSTRING, 0, (LPARAM)relPath);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

/* ════════════════════════════════════════════════════════════
   Modern folder picker — same dialog style as file picker
   Uses IFileOpenDialog (Vista+) with FOS_PICKFOLDERS
════════════════════════════════════════════════════════════ */
static BOOL PickFolder(HWND hwnd, wchar_t *outPath, int maxCch) {
    IFileOpenDialog *pfd = NULL;
    BOOL ok = FALSE;
    HRESULT hr;

    hr = CoCreateInstance(&CLS_FileOpenDialog, NULL,
                          CLSCTX_INPROC_SERVER,
                          &IID_FileOpenDialog,
                          (LPVOID*)&pfd);
    if (SUCCEEDED(hr) && pfd) {
        DWORD opts = 0;
        IFileOpenDialog_GetOptions(pfd, &opts);
        IFileOpenDialog_SetOptions(pfd,
            opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        IFileOpenDialog_SetTitle(pfd, L"Select Folder");

        hr = IFileOpenDialog_Show(pfd, hwnd);
        if (SUCCEEDED(hr)) {
            IShellItem *psi = NULL;
            hr = IFileOpenDialog_GetResult(pfd, &psi);
            if (SUCCEEDED(hr) && psi) {
                PWSTR p = NULL;
                if (SUCCEEDED(IShellItem_GetDisplayName(
                        psi, SIGDN_FILESYSPATH, &p)) && p) {
                    wcsncpy(outPath, p, maxCch-1);
                    outPath[maxCch-1] = L'\0';
                    CoTaskMemFree(p);
                    ok = TRUE;
                }
                IShellItem_Release(psi);
            }
        }
        IFileOpenDialog_Release(pfd);
    }

    /* Fallback for XP / COM failure */
    if (!ok) {
        BROWSEINFOW bi;
        wchar_t dir[MAX_PATH] = {0};
        PIDLIST_ABSOLUTE pid;
        ZeroMemory(&bi, sizeof(bi));
        bi.hwndOwner = hwnd; bi.pszDisplayName = dir;
        bi.lpszTitle = L"Select Folder";
        bi.ulFlags   = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        pid = SHBrowseForFolderW(&bi);
        if (pid) {
            SHGetPathFromIDListW(pid, outPath);
            CoTaskMemFree(pid);
            ok = TRUE;
        }
    }
    return ok;
}

/* ════════════════════════════════════════════════════════════
   Create nested output directories
════════════════════════════════════════════════════════════ */
static void MakeDirs(const wchar_t *filePath) {
    wchar_t tmp[MAX_PATH]; wchar_t *p, *last;
    wcscpy(tmp, filePath);
    last = wcsrchr(tmp, L'\\');
    if (last) *last = L'\0';
    for (p = tmp + 3; *p; p++) {
        if (*p == L'\\') { *p = L'\0'; CreateDirectoryW(tmp,NULL); *p = L'\\'; }
    }
    CreateDirectoryW(tmp, NULL);
}

/* ════════════════════════════════════════════════════════════
   VS Code automation — reliable focus via AttachThreadInput
════════════════════════════════════════════════════════════ */
typedef struct { HWND found; } VSF;
static BOOL CALLBACK FindVSCb(HWND h, LPARAM lp) {
    wchar_t cls[64]={0}, title[256]={0};
    GetClassNameW(h,cls,64); GetWindowTextW(h,title,256);
    if (IsWindowVisible(h) && wcsstr(cls, L"Chrome_WidgetWin") &&
        (wcsstr(title,L"Visual Studio Code") || wcsstr(title,L"Code -"))) {
        ((VSF*)lp)->found = h; return FALSE;
    }
    return TRUE;
}

static HWND WaitForVSCode(int timeoutMs) {
    int elapsed = 0;
    while (elapsed < timeoutMs) {
        VSF vf = {NULL};
        EnumWindows(FindVSCb, (LPARAM)&vf);
        if (vf.found) return vf.found;
        Sleep(300); elapsed += 300;
    }
    return NULL;
}

/* Reliable focus steal using AttachThreadInput */
static void FocusHwnd(HWND target) {
    DWORD fgTid, myTid;
    if (!target || !IsWindow(target)) return;
    ShowWindow(target, SW_RESTORE);
    fgTid = GetWindowThreadProcessId(GetForegroundWindow(), NULL);
    myTid = GetCurrentThreadId();
    if (fgTid != myTid) {
        AttachThreadInput(myTid, fgTid, TRUE);
        SetForegroundWindow(target);
        BringWindowToTop(target);
        SetFocus(target);
        AttachThreadInput(myTid, fgTid, FALSE);
    } else {
        SetForegroundWindow(target);
        BringWindowToTop(target);
    }
    Sleep(150);
}

/* Open file in VS Code and wait until its window is focused */
static HWND OpenInVSCode(const wchar_t *filepath) {
    wchar_t params[MAX_PATH+64];
    SHELLEXECUTEINFOW sei;
    HWND vsWnd;

    /* Use --reuse-window --goto file:1:1 so VS Code navigates to line 1 */
    _snwprintf(params, MAX_PATH+64,
               L"/c code --reuse-window --goto \"%ls:1:1\"", filepath);

    ZeroMemory(&sei, sizeof(sei));
    sei.cbSize       = sizeof(sei);
    sei.fMask        = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb       = L"open";
    sei.lpFile       = L"cmd.exe";
    sei.lpParameters = params;
    sei.nShow        = SW_HIDE;

    if (!ShellExecuteExW(&sei)) {
        /* Fallback: direct Code.exe */
        wchar_t appData[MAX_PATH], codePath[MAX_PATH];
        SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, appData);
        _snwprintf(codePath, MAX_PATH,
                   L"%ls\\Programs\\Microsoft VS Code\\Code.exe", appData);
        sei.lpFile = codePath;
        _snwprintf(params, MAX_PATH+64,
                   L"--reuse-window --goto \"%ls:1:1\"", filepath);
        sei.lpParameters = params;
        sei.nShow = SW_SHOWNORMAL;
        ShellExecuteExW(&sei);
    }
    if (sei.hProcess) CloseHandle(sei.hProcess);

    /* Wait up to 6s for VS Code window */
    vsWnd = WaitForVSCode(6000);
    if (vsWnd) {
        FocusHwnd(vsWnd);
        Sleep(400); /* let editor tab settle */
        /* Send Ctrl+Home to guarantee cursor at file start */
        {
            INPUT inp[4];
            ZeroMemory(inp, sizeof(inp));
            inp[0].type=INPUT_KEYBOARD; inp[0].ki.wVk=VK_CONTROL;
            inp[1].type=INPUT_KEYBOARD; inp[1].ki.wVk=VK_HOME;
            inp[2]=inp[1]; inp[2].ki.dwFlags=KEYEVENTF_KEYUP;
            inp[3]=inp[0]; inp[3].ki.dwFlags=KEYEVENTF_KEYUP;
            SendInput(4, inp, sizeof(INPUT));
            Sleep(100);
        }
    }
    return vsWnd;
}

/* ════════════════════════════════════════════════════════════
   SendInput helpers
════════════════════════════════════════════════════════════ */
static void SendUnicode(WCHAR c) {
    INPUT inp[2];
    ZeroMemory(inp, sizeof(inp));
    inp[0].type=INPUT_KEYBOARD; inp[0].ki.wScan=c;
    inp[0].ki.dwFlags=KEYEVENTF_UNICODE;
    inp[1]=inp[0]; inp[1].ki.dwFlags=KEYEVENTF_UNICODE|KEYEVENTF_KEYUP;
    SendInput(2, inp, sizeof(INPUT));
}
static void SendVKey(WORD vk) {
    INPUT inp[2];
    ZeroMemory(inp, sizeof(inp));
    inp[0].type=INPUT_KEYBOARD; inp[0].ki.wVk=vk;
    inp[1]=inp[0]; inp[1].ki.dwFlags=KEYEVENTF_KEYUP;
    SendInput(2, inp, sizeof(INPUT));
}
static void SendCtrlS(void) {
    INPUT inp[4];
    ZeroMemory(inp, sizeof(inp));
    inp[0].type=INPUT_KEYBOARD; inp[0].ki.wVk=VK_CONTROL;
    inp[1].type=INPUT_KEYBOARD; inp[1].ki.wVk='S';
    inp[2]=inp[1]; inp[2].ki.dwFlags=KEYEVENTF_KEYUP;
    inp[3]=inp[0]; inp[3].ki.dwFlags=KEYEVENTF_KEYUP;
    SendInput(4, inp, sizeof(INPUT));
}

/* ════════════════════════════════════════════════════════════
   Read file as UTF-16 (supports UTF-8 and ANSI)
════════════════════════════════════════════════════════════ */
static wchar_t *ReadWide(const wchar_t *path, size_t *outLen) {
    FILE *f; long sz; char *raw; int wlen,r; wchar_t *wb;
    f = _wfopen(path, L"rb");
    if (!f) return NULL;
    fseek(f,0,SEEK_END); sz=ftell(f); rewind(f);
    if (sz<=0){fclose(f);*outLen=0;return _wcsdup(L"");}
    raw=(char*)malloc(sz+1); if(!raw){fclose(f);return NULL;}
    fread(raw,1,sz,f); raw[sz]='\0'; fclose(f);
    wlen=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,raw,sz,NULL,0);
    if(!wlen) wlen=MultiByteToWideChar(CP_ACP,0,raw,sz,NULL,0);
    if(!wlen){free(raw);return NULL;}
    wb=(wchar_t*)malloc((wlen+1)*sizeof(wchar_t));
    if(!wb){free(raw);return NULL;}
    r=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,raw,sz,wb,wlen);
    if(!r) MultiByteToWideChar(CP_ACP,0,raw,sz,wb,wlen);
    wb[wlen]=L'\0'; free(raw); *outLen=(size_t)wlen; return wb;
}

/* ════════════════════════════════════════════════════════════
   Thread-safe UI posting
════════════════════════════════════════════════════════════ */
static void PostStat(const wchar_t *fmt, ...) {
    wchar_t *b=(wchar_t*)malloc(512*sizeof(wchar_t)); va_list v;
    if(!b)return; va_start(v,fmt); _vsnwprintf(b,512,fmt,v); va_end(v);
    PostMessage(G.hWnd, WM_SET_STATUS, 0, (LPARAM)b);
}
static void PostLog(const wchar_t *fmt, ...) {
    wchar_t *b=(wchar_t*)malloc(512*sizeof(wchar_t)); va_list v;
    if(!b)return; va_start(v,fmt); _vsnwprintf(b,512,fmt,v); va_end(v);
    PostMessage(G.hWnd, WM_APPEND_LOG, 0, (LPARAM)b);
}

/* ════════════════════════════════════════════════════════════
   Type a wide-char buffer, posting progress updates
════════════════════════════════════════════════════════════ */
static BOOL TypeBuf(const wchar_t *text, size_t len,
                    long long off, long long grand) {
    size_t i;
    for (i=0; i<len; i++) {
        wchar_t c;
        if (!InterlockedCompareExchange(&G.typing,1,1)) return FALSE;
        c = text[i];
        if      (c==L'\r') continue;
        else if (c==L'\n') SendVKey(VK_RETURN);
        else if (c==L'\t') SendVKey(VK_TAB);
        else               SendUnicode(c);
        if (i%40==0)
            PostMessage(G.hWnd, WM_CHAR_PROG,
                        (WPARAM)(UINT_PTR)(off+(long long)i),
                        (LPARAM)(UINT_PTR)grand);
        Sleep(G.delayMs);
    }
    PostMessage(G.hWnd, WM_CHAR_PROG,
                (WPARAM)(UINT_PTR)(off+(long long)len),
                (LPARAM)(UINT_PTR)grand);
    return TRUE;
}

/* ════════════════════════════════════════════════════════════
   Typing Thread
   Fix: each file created exactly ONCE, no duplication
════════════════════════════════════════════════════════════ */
static DWORD WINAPI TypingThread(LPVOID param) {
    int       i, count     = G.qCount;
    long long grand        = G.totalChars;
    long long charsDone    = 0;
    wchar_t  *doneMsg;
    (void)param;

    for (i=0; i<count; i++) {
        FileEntry *fe;
        wchar_t   *wtext;
        size_t     wlen;
        BOOL       ok;

        if (!InterlockedCompareExchange(&G.typing,1,1)) break;

        fe = &G.queue[i];
        PostMessage(G.hWnd, WM_FILE_PROG, (WPARAM)i, (LPARAM)count);
        PostStat(L"[%d/%d] %ls", i+1, count, fe->name);

        wlen=0; wtext=ReadWide(fe->src, &wlen);
        if (!wtext) {
            PostLog(L"[SKIP] Cannot read: %ls", fe->name);
            continue;
        }

        /* VS Code mode:
           - Create output file ONCE (only if it doesn't exist yet)
           - Open in VS Code and wait for focus                        */
        if (G.useVSCode && fe->out[0]) {
            DWORD attr = GetFileAttributesW(fe->out);
            if (attr == INVALID_FILE_ATTRIBUTES) {
                /* File does not exist — create it now (once only) */
                FILE *fo;
                MakeDirs(fe->out);
                fo = _wfopen(fe->out, L"w");
                if (fo) fclose(fo);
            }
            PostStat(L"Opening VS Code: %ls", fe->name);
            OpenInVSCode(fe->out); /* opens and auto-focuses */
        }

        PostStat(L"Typing [%d/%d]: %ls", i+1, count, fe->name);
        ok = TypeBuf(wtext, wlen, charsDone, grand);
        charsDone += (long long)wlen;
        free(wtext);

        if (!ok) {
            PostLog(L"[STOP] Halted at file %d: %ls", i+1, fe->name);
            break;
        }

        /* Save in VS Code after each file */
        if (G.useVSCode && fe->out[0]) {
            Sleep(200); SendCtrlS(); Sleep(400);
        }

        PostLog(L"[DONE] %ls", fe->name);

        /* Brief pause between files (non-VS Code) */
        if (!G.useVSCode && i+1<count)
            Sleep(400);
    }

    doneMsg = (wchar_t*)malloc(128*sizeof(wchar_t));
    if (doneMsg) {
        if (InterlockedCompareExchange(&G.typing,0,0))
            _snwprintf(doneMsg,128,L"All done! %d file(s) typed.", count);
        else
            wcscpy(doneMsg, L"Stopped by user.");
    }
    InterlockedExchange(&G.typing, 0);
    PostMessage(G.hWnd, WM_ALL_DONE, 0, (LPARAM)doneMsg);
    return 0;
}

/* ════════════════════════════════════════════════════════════
   Log append (main thread)
════════════════════════════════════════════════════════════ */
static void AppendLog(const wchar_t *msg) {
    int n = GetWindowTextLength(G.hEditLog);
    SendMessage(G.hEditLog, EM_SETSEL,    (WPARAM)n,    (LPARAM)n);
    SendMessage(G.hEditLog, EM_REPLACESEL, FALSE, (LPARAM)msg);
    SendMessage(G.hEditLog, EM_REPLACESEL, FALSE, (LPARAM)L"\r\n");
    SendMessage(G.hEditLog, EM_SCROLLCARET, 0, 0);
}

/* ════════════════════════════════════════════════════════════
   Show preview vs queue list
════════════════════════════════════════════════════════════ */
static void ToggleMode(void) {
    ShowWindow(G.hEditPreview, G.mode==0 ? SW_SHOW : SW_HIDE);
    ShowWindow(G.hListQueue,   G.mode==1 ? SW_SHOW : SW_HIDE);
    EnableWindow(G.hBtnBrowseOut,  G.mode==1);
    EnableWindow(G.hCheckVSCode,   G.mode==1);
    EnableWindow(G.hCheckRecurse,  G.mode==1);
}

/* ════════════════════════════════════════════════════════════
   Draw rounded card helper (pure C)
════════════════════════════════════════════════════════════ */
static void DrawCard(HDC hdc, int x, int y, int w, int h,
                     COLORREF fill, COLORREF border, int r) {
    RECT   rc = {x,y,x+w,y+h};
    HBRUSH br = CreateSolidBrush(fill);
    HPEN  pen = CreatePen(PS_SOLID,1,border);
    HBRUSH ob = (HBRUSH)SelectObject(hdc,br);
    HPEN   op = (HPEN)  SelectObject(hdc,pen);
    RoundRect(hdc,rc.left,rc.top,rc.right,rc.bottom,r,r);
    SelectObject(hdc,ob); SelectObject(hdc,op);
    DeleteObject(br); DeleteObject(pen);
}

/* ════════════════════════════════════════════════════════════
   Build all child controls  (window coords, 570×830 client)
════════════════════════════════════════════════════════════ */
static void BuildUI(HINSTANCE hi) {
    HWND hw = G.hWnd;

    /* ── Fonts ── */
    G.hFTitle = CreateFontW(28,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
        DEFAULT_PITCH,L"Segoe UI");
    G.hFBold  = CreateFontW(14,0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
        DEFAULT_PITCH,L"Segoe UI");
    G.hFUI    = CreateFontW(14,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
        DEFAULT_PITCH,L"Segoe UI");
    G.hFInfo  = CreateFontW(16,0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
        DEFAULT_PITCH,L"Segoe UI");
    G.hFMono  = CreateFontW(13,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
        FIXED_PITCH,L"Consolas");
    G.hFSmall = CreateFontW(12,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
        DEFAULT_PITCH,L"Segoe UI");

    /* ── Brushes ── */
    G.hBrBg    = CreateSolidBrush(C_BG);
    G.hBrCard  = CreateSolidBrush(C_CARD);
    G.hBrMono  = CreateSolidBrush(C_MONO);
    G.hBrHiBox = CreateSolidBrush(C_HIBOX);

/* macros */
#define MK(cls,txt,sty,x,y,w,h,id) \
    CreateWindowExW(0,cls,txt,WS_CHILD|WS_VISIBLE|(sty),\
                    x,y,w,h,hw,(HMENU)(UINT_PTR)(id),hi,NULL)
#define SF(f,c) SendMessage(c,WM_SETFONT,(WPARAM)(f),TRUE)

    /* ── SOURCE row ── */
    G.hRadioFile = MK(L"BUTTON",L"Single File",
        BS_AUTORADIOBUTTON|WS_GROUP, 44,104,120,24,ID_RADIO_FILE);
    SF(G.hFUI,G.hRadioFile);
    SendMessage(G.hRadioFile,BM_SETCHECK,BST_CHECKED,0);

    G.hRadioFolder = MK(L"BUTTON",L"Entire Folder",
        BS_AUTORADIOBUTTON, 174,104,140,24,ID_RADIO_FOLDER);
    SF(G.hFUI,G.hRadioFolder);

    G.hBtnBrowseSrc = MK(L"BUTTON",L"Browse",
        BS_PUSHBUTTON, 430,100,106,30,ID_BTN_BROWSE_SRC);
    SF(G.hFUI,G.hBtnBrowseSrc);

    G.hStaticSrc = MK(L"STATIC",L"No source selected\x2026",
        SS_LEFT|SS_ENDELLIPSIS, 44,134,492,18,SID_SRC_PATH);
    SF(G.hFSmall,G.hStaticSrc);

    /* ── OUTPUT row ── */
    G.hCheckVSCode = MK(L"BUTTON",L"Create && type in VS Code",
        BS_AUTOCHECKBOX, 44,178,236,24,ID_CHECK_VSCODE);
    SF(G.hFUI,G.hCheckVSCode);
    EnableWindow(G.hCheckVSCode,FALSE);

    G.hCheckRecurse = MK(L"BUTTON",L"Include subfolders",
        BS_AUTOCHECKBOX, 292,178,168,24,ID_CHECK_RECURSE);
    SF(G.hFUI,G.hCheckRecurse);
    EnableWindow(G.hCheckRecurse,FALSE);

    G.hBtnBrowseOut = MK(L"BUTTON",L"Output Folder",
        BS_PUSHBUTTON, 430,174,106,30,ID_BTN_BROWSE_OUT);
    SF(G.hFUI,G.hBtnBrowseOut);
    EnableWindow(G.hBtnBrowseOut,FALSE);

    G.hStaticOut = MK(L"STATIC",L"Output: (same folder as source)",
        SS_LEFT|SS_ENDELLIPSIS, 44,208,492,18,SID_OUT_PATH);
    SF(G.hFSmall,G.hStaticOut);

    /* ── SPEED row ── */
    {
        HWND lbl = MK(L"STATIC",L"Words per minute:",SS_LEFT,
                      44,258,160,22,0);
        SF(G.hFUI,lbl);
    }
    G.hEditWPM = MK(L"EDIT",L"60",
        WS_BORDER|ES_NUMBER|ES_CENTER, 208,255,72,28,ID_EDIT_WPM);
    SF(G.hFUI,G.hEditWPM);

    G.hSpinWPM = CreateWindowW(UPDOWN_CLASSW,NULL,
        WS_CHILD|WS_VISIBLE|UDS_SETBUDDYINT|UDS_ALIGNRIGHT|
        UDS_AUTOBUDDY|UDS_ARROWKEYS,
        0,0,0,0,hw,(HMENU)ID_SPIN_WPM,hi,NULL);
    SendMessage(G.hSpinWPM,UDM_SETRANGE32,1,2000);
    SendMessage(G.hSpinWPM,UDM_SETPOS32,0,60);

    /* Large readable delay and estimated-time boxes */
    G.hStaticDelay = MK(L"STATIC",L"200 ms / keystroke",
        SS_CENTER|SS_SUNKEN, 292,252,120,34,SID_DELAY_BOX);
    SF(G.hFInfo,G.hStaticDelay);

    G.hStaticEst = MK(L"STATIC",L"Est. time:  \x2014",
        SS_CENTER|SS_SUNKEN, 422,252,114,34,SID_EST_BOX);
    SF(G.hFInfo,G.hStaticEst);

    /* ── PREVIEW / QUEUE ── */
    G.hEditPreview = CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",
        L"Select a file to preview\x2026",
        WS_CHILD|WS_VISIBLE|WS_VSCROLL|
        ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,
        44,312,492,136,hw,(HMENU)ID_EDIT_PREVIEW,hi,NULL);
    SF(G.hFMono,G.hEditPreview);

    G.hListQueue = CreateWindowExW(WS_EX_CLIENTEDGE,L"LISTBOX",NULL,
        WS_CHILD|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,
        44,312,492,136,hw,(HMENU)ID_LIST_QUEUE,hi,NULL);
    SF(G.hFMono,G.hListQueue);

    /* ── PROGRESS ── */
    G.hStaticFileProg = MK(L"STATIC",L"File: \x2014",
        SS_LEFT, 44,462,492,18,SID_FILE_PROG);
    SF(G.hFSmall,G.hStaticFileProg);

    G.hProgFile = CreateWindowW(PROGRESS_CLASSW,NULL,
        WS_CHILD|WS_VISIBLE, 44,482,492,10,
        hw,(HMENU)ID_PROGRESS_FILE,hi,NULL);
    SendMessage(G.hProgFile,PBM_SETRANGE32,0,1000);

    G.hStaticCharProg = MK(L"STATIC",L"Characters: \x2014",
        SS_LEFT, 44,498,492,18,SID_CHAR_PROG);
    SF(G.hFSmall,G.hStaticCharProg);

    G.hProgChar = CreateWindowW(PROGRESS_CLASSW,NULL,
        WS_CHILD|WS_VISIBLE, 44,518,492,10,
        hw,(HMENU)ID_PROGRESS_CHAR,hi,NULL);
    SendMessage(G.hProgChar,PBM_SETRANGE32,0,1000);

    /* ── STATUS ── */
    G.hStaticStatus = MK(L"STATIC",L"Load a file or folder to get started.",
        SS_CENTER, 44,536,492,24,SID_STATUS);
    SF(G.hFUI,G.hStaticStatus);

    /* ── BUTTONS ── */
    G.hBtnStart = MK(L"BUTTON",L"START TYPING",
        BS_PUSHBUTTON|WS_DISABLED, 116,570,180,44,ID_BTN_START);
    SF(G.hFBold,G.hBtnStart);

    G.hBtnStop = MK(L"BUTTON",L"STOP",
        BS_PUSHBUTTON|WS_DISABLED, 312,570,140,44,ID_BTN_STOP);
    SF(G.hFBold,G.hBtnStop);

    /* ── LOG ── */
    {
        HWND lbl = MK(L"STATIC",L"ACTIVITY LOG",SS_LEFT,44,628,200,18,0);
        SF(G.hFSmall,lbl);
    }
    G.hEditLog = CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",NULL,
        WS_CHILD|WS_VISIBLE|WS_VSCROLL|
        ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,
        44,648,492,140,hw,(HMENU)ID_EDIT_LOG,hi,NULL);
    SF(G.hFMono,G.hEditLog);

#undef MK
#undef SF

    G.mode=0; G.wpm=60; G.delayMs=WpmToMs(60);
    ToggleMode(); RefreshSpeedUI();
}

/* ════════════════════════════════════════════════════════════
   Paint — background, section headers, cards
════════════════════════════════════════════════════════════ */
static void OnPaint(HWND hw) {
    PAINTSTRUCT ps;
    HDC   hdc = BeginPaint(hw, &ps);
    RECT  rc;
    HFONT old;
    HPEN  pen, op;
    GetClientRect(hw, &rc);

    FillRect(hdc, &rc, G.hBrBg);
    SetBkMode(hdc, TRANSPARENT);

    /* Title */
    old = (HFONT)SelectObject(hdc, G.hFTitle);
    SetTextColor(hdc, C_TEXT);
    TextOutW(hdc, 44, 22, L"AutoTyper Pro", 13);

    /* Subtitle */
    SelectObject(hdc, G.hFSmall);
    SetTextColor(hdc, C_DIM);
    TextOutW(hdc, 46, 58,
             L"KEYBOARD AUTOMATION  |  ALL FILE TYPES  |  VS CODE READY", 56);

    /* Accent divider */
    pen = CreatePen(PS_SOLID,2,C_ACCENT);
    op  = (HPEN)SelectObject(hdc,pen);
    MoveToEx(hdc,44,82,NULL); LineTo(hdc,536,82);
    SelectObject(hdc,op); DeleteObject(pen);

    /* Section labels */
    SelectObject(hdc, G.hFSmall);
    SetTextColor(hdc, C_ACCENT);
    TextOutW(hdc,44, 88, L"SOURCE",          6);
    TextOutW(hdc,44,160, L"OUTPUT",          6);
    TextOutW(hdc,44,238, L"SPEED",           5);
    TextOutW(hdc,44,294, G.mode==0
             ? L"FILE PREVIEW" : L"FILE QUEUE",
             G.mode==0 ? 12 : 10);
    TextOutW(hdc,44,618, L"ACTIVITY LOG",   12);

    /* Cards */
    DrawCard(hdc, 38, 96,500,66, C_CARD,  C_BORDER,8);
    DrawCard(hdc, 38,168,500,58, C_CARD,  C_BORDER,8);
    DrawCard(hdc, 38,246,500,52, C_CARD2, C_BORDER,8);

    /* Colour the speed info boxes with accent-tinted background */
    DrawCard(hdc, 290,250,124,38, C_HIBOX, C_ACCENT,6);
    DrawCard(hdc, 420,250,118,38, C_HIBOX, C_ACCENT,6);

    SelectObject(hdc, old);
    EndPaint(hw, &ps);
}

/* ════════════════════════════════════════════════════════════
   Window Procedure
════════════════════════════════════════════════════════════ */
static LRESULT CALLBACK WndProc(HWND hw, UINT msg,
                                WPARAM wp, LPARAM lp) {
    switch (msg) {

    case WM_CREATE:
        G.hWnd = hw;
        BuildUI(((CREATESTRUCT*)lp)->hInstance);
        return 0;

    case WM_PAINT: OnPaint(hw); return 0;

    /* Dark theme */
    case WM_CTLCOLORSTATIC: {
        HDC h=(HDC)wp; HWND c=(HWND)lp;
        SetBkMode(h,TRANSPARENT);
        if      (c==G.hStaticStatus)
            { SetTextColor(h,C_TEXT);   return (LRESULT)G.hBrBg; }
        else if (c==G.hStaticDelay || c==G.hStaticEst)
            { SetTextColor(h,C_TEXT);   return (LRESULT)G.hBrHiBox; }
        else if (c==G.hStaticSrc || c==G.hStaticOut ||
                 c==G.hStaticFileProg || c==G.hStaticCharProg)
            { SetTextColor(h,C_SUB);    return (LRESULT)G.hBrBg; }
        else  { SetTextColor(h,C_TEXT); return (LRESULT)G.hBrBg; }
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC h=(HDC)wp;
        SetBkColor(h,C_MONO); SetTextColor(h,C_SUB);
        return (LRESULT)G.hBrMono;
    }
    case WM_CTLCOLORBTN: {
        HDC h=(HDC)wp;
        SetBkMode(h,TRANSPARENT);
        return (LRESULT)G.hBrBg;
    }

    case WM_COMMAND: {
        int id=LOWORD(wp), ntf=HIWORD(wp);

        if (id==ID_RADIO_FILE)   { G.mode=0; ToggleMode(); QueueClear(); RefreshSpeedUI(); }
        if (id==ID_RADIO_FOLDER) { G.mode=1; ToggleMode(); QueueClear(); RefreshSpeedUI(); }

        if (id==ID_CHECK_VSCODE) {
            G.useVSCode =
                (SendMessage(G.hCheckVSCode,BM_GETCHECK,0,0)==BST_CHECKED);
            EnableWindow(G.hBtnBrowseOut, G.useVSCode);
        }
        if (id==ID_CHECK_RECURSE) {
            G.recurse =
                (SendMessage(G.hCheckRecurse,BM_GETCHECK,0,0)==BST_CHECKED);
            if (G.mode==1 && G.srcPath[0]) {
                wchar_t lbl[64];
                QueueClear();
                ScanDir(G.srcPath,L"",G.outPath,(BOOL)G.recurse);
                _snwprintf(lbl,64,L"%d file(s) queued",G.qCount);
                SetWindowTextW(G.hStaticStatus,lbl);
                RefreshSpeedUI();
                EnableWindow(G.hBtnStart, G.qCount>0);
            }
        }
        if (id==ID_EDIT_WPM && ntf==EN_CHANGE) RefreshSpeedUI();

        /* ── Browse source ── */
        if (id==ID_BTN_BROWSE_SRC) {
            if (G.mode==0) {
                /* Single file — standard open dialog */
                OPENFILENAMEW ofn; wchar_t file[MAX_PATH]={0};
                ZeroMemory(&ofn,sizeof(ofn));
                ofn.lStructSize=sizeof(ofn); ofn.hwndOwner=hw;
                ofn.lpstrFilter=
                    L"All Files (*.*)\0*.*\0"
                    L"Web (html,css,js)\0*.html;*.htm;*.css;*.js;*.ts;*.jsx;*.tsx\0"
                    L"Source Code\0*.c;*.cpp;*.h;*.py;*.java;*.cs;*.go;*.rs\0"
                    L"Text & Data\0*.txt;*.md;*.json;*.xml;*.yaml;*.csv;*.log\0";
                ofn.lpstrFile=file; ofn.nMaxFile=MAX_PATH;
                ofn.Flags=OFN_FILEMUSTEXIST;
                ofn.lpstrTitle=L"Select Source File";
                if (GetOpenFileNameW(&ofn)) {
                    wchar_t *base; size_t wl=0; wchar_t *wt;
                    wcscpy(G.srcPath,file);
                    base=wcsrchr(file,L'\\');
                    SetWindowTextW(G.hStaticSrc, base?base+1:file);
                    wt=ReadWide(file,&wl);
                    if (wt) {
                        size_t p=wl<900?wl:900; wchar_t sv=wt[p];
                        wt[p]=L'\0'; SetWindowTextW(G.hEditPreview,wt);
                        wt[p]=sv; free(wt);
                    }
                    QueueClear();
                    QueueAdd(file,L"",base?base+1:file);
                    RefreshSpeedUI();
                    SetWindowTextW(G.hStaticStatus,
                                   L"File loaded \x2014 ready to type.");
                    EnableWindow(G.hBtnStart,TRUE);
                }
            } else {
                /* Entire folder — modern Vista dialog (same look as file picker) */
                wchar_t dir[MAX_PATH]={0};
                if (PickFolder(hw, dir, MAX_PATH)) {
                    wchar_t lbl[64];
                    wcscpy(G.srcPath, dir);
                    SetWindowTextW(G.hStaticSrc, dir);
                    QueueClear();
                    ScanDir(G.srcPath,L"",G.outPath,(BOOL)G.recurse);
                    _snwprintf(lbl,64,L"%d file(s) found and queued",G.qCount);
                    SetWindowTextW(G.hStaticStatus,lbl);
                    RefreshSpeedUI();
                    EnableWindow(G.hBtnStart, G.qCount>0);
                    if (G.qCount==0)
                        MessageBoxW(hw,
                            L"No files found in the selected folder.",
                            L"Empty Folder", MB_ICONINFORMATION);
                }
            }
            /* Repaint section header (mode may have changed label) */
            InvalidateRect(hw, NULL, FALSE);
        }

        /* ── Browse output ── */
        if (id==ID_BTN_BROWSE_OUT) {
            wchar_t dir[MAX_PATH]={0};
            if (PickFolder(hw, dir, MAX_PATH)) {
                wcscpy(G.outPath, dir);
                SetWindowTextW(G.hStaticOut, dir);
                /* Rebuild queue with new output paths */
                if (G.srcPath[0] && G.mode==1) {
                    QueueClear();
                    ScanDir(G.srcPath,L"",G.outPath,(BOOL)G.recurse);
                    RefreshSpeedUI();
                }
            }
        }

        /* ── Start ── */
        if (id==ID_BTN_START) {
            wchar_t buf[16]={0}, cm[80];
            if (G.qCount==0) {
                MessageBoxW(hw,L"No files loaded. Please select a file or folder first.",
                            L"Nothing to type",MB_ICONWARNING);
                return 0;
            }
            if (G.useVSCode && !G.outPath[0]) {
                MessageBoxW(hw,
                    L"Please select an Output Folder before using VS Code mode.",
                    L"Output folder required", MB_ICONWARNING);
                return 0;
            }
            GetWindowTextW(G.hEditWPM,buf,16);
            G.wpm=max(1,_wtoi(buf)); G.delayMs=WpmToMs(G.wpm);
            InterlockedExchange(&G.typing,1);
            G.countdown=3;
            EnableWindow(G.hBtnStart,FALSE);
            EnableWindow(G.hBtnStop, TRUE);
            SendMessage(G.hProgFile,PBM_SETPOS,0,0);
            SendMessage(G.hProgChar,PBM_SETPOS,0,0);
            AppendLog(L"═══ Session started ═══");
            _snwprintf(cm,80,
                       L"Starting in %d\x2026  Switch to target window!",
                       G.countdown);
            SetWindowTextW(G.hStaticStatus,cm);
            SetTimer(hw,ID_TIMER_COUNTDOWN,1000,NULL);
        }

        /* ── Stop ── */
        if (id==ID_BTN_STOP) {
            InterlockedExchange(&G.typing,0);
            KillTimer(hw,ID_TIMER_COUNTDOWN);
            EnableWindow(G.hBtnStop, FALSE);
            EnableWindow(G.hBtnStart,TRUE);
            SetWindowTextW(G.hStaticStatus,L"Stopping\x2026");
        }
        return 0;
    }

    case WM_TIMER:
        if (wp==ID_TIMER_COUNTDOWN) {
            G.countdown--;
            if (G.countdown>0) {
                wchar_t cm[80];
                _snwprintf(cm,80,
                           L"Starting in %d\x2026  Switch to target window!",
                           G.countdown);
                SetWindowTextW(G.hStaticStatus,cm);
            } else {
                HANDLE ht;
                KillTimer(hw,ID_TIMER_COUNTDOWN);
                SetWindowTextW(G.hStaticStatus,L"Typing\x2026");
                if (InterlockedCompareExchange(&G.typing,1,1)) {
                    ht = CreateThread(NULL,0,TypingThread,NULL,0,NULL);
                    if (ht) CloseHandle(ht);
                }
            }
        }
        return 0;

    /* ── Thread → UI ── */
    case WM_CHAR_PROG: {
        long long done =(long long)(UINT_PTR)wp;
        long long total=(long long)(UINT_PTR)lp;
        if (total>0) {
            int pct=(int)((double)done/(double)total*1000.0);
            wchar_t lbl[96];
            SendMessage(G.hProgChar,PBM_SETPOS,(WPARAM)pct,0);
            _snwprintf(lbl,96,L"Characters: %lld / %lld  (%d%%)",
                       done,total,(int)((double)done/total*100));
            SetWindowTextW(G.hStaticCharProg,lbl);
            /* Update estimated time remaining */
            if (G.delayMs>0 && done<total) {
                long long rem = total - done;
                wchar_t est[48], tmp[96];
                FormatTime(rem, G.delayMs, est, 48);
                _snwprintf(tmp,96,L"Est. time:  %ls",est);
                SetWindowTextW(G.hStaticEst, tmp);
            }
        }
        return 0;
    }
    case WM_FILE_PROG: {
        int idx=(int)wp, total=(int)lp;
        if (total>0) {
            int pct=(int)((double)idx/(double)total*1000.0);
            wchar_t lbl[80];
            SendMessage(G.hProgFile,PBM_SETPOS,(WPARAM)pct,0);
            _snwprintf(lbl,80,L"File:  %d / %d",idx+1,total);
            SetWindowTextW(G.hStaticFileProg,lbl);
        }
        return 0;
    }
    case WM_SET_STATUS: {
        wchar_t *m=(wchar_t*)lp;
        if(m){SetWindowTextW(G.hStaticStatus,m);free(m);}
        return 0;
    }
    case WM_APPEND_LOG: {
        wchar_t *m=(wchar_t*)lp;
        if(m){AppendLog(m);free(m);}
        return 0;
    }
    case WM_ALL_DONE: {
        wchar_t *m=(wchar_t*)lp;
        EnableWindow(G.hBtnStart,TRUE);
        EnableWindow(G.hBtnStop, FALSE);
        SendMessage(G.hProgFile,PBM_SETPOS,1000,0);
        SendMessage(G.hProgChar,PBM_SETPOS,1000,0);
        if (m) { SetWindowTextW(G.hStaticStatus,m); AppendLog(m); free(m); }
        AppendLog(L"═══ Session ended ═══");
        RefreshSpeedUI(); /* restore est time display */
        return 0;
    }

    case WM_DESTROY:
        InterlockedExchange(&G.typing,0);
        DeleteObject(G.hBrBg); DeleteObject(G.hBrCard);
        DeleteObject(G.hBrMono); DeleteObject(G.hBrHiBox);
        PostQuitMessage(0);
        return 0;

    default:
        return DefWindowProcW(hw,msg,wp,lp);
    }
    return 0;
}

/* ════════════════════════════════════════════════════════════
   WinMain
════════════════════════════════════════════════════════════ */
int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp,
                   LPSTR lc, int ns) {
    INITCOMMONCONTROLSEX icc;
    WNDCLASSEXW wc;
    HWND hWnd;
    MSG  msg;
    (void)hp; (void)lc;

    CoInitialize(NULL);

    icc.dwSize=sizeof(icc);
    icc.dwICC =ICC_PROGRESS_CLASS|ICC_UPDOWN_CLASS|ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    ZeroMemory(&G,sizeof(G)); G.hInst=hi;

    ZeroMemory(&wc,sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW|CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hi;
    wc.hCursor       = LoadCursor(NULL,IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(C_BG);
    wc.lpszClassName = L"AutoTyperPro2";
    wc.hIcon         = LoadIcon(NULL,IDI_APPLICATION);
    wc.hIconSm       = LoadIcon(NULL,IDI_APPLICATION);
    RegisterClassExW(&wc);

    /* Window: 580 wide × 830 tall (client area ≈ 562 × 800) */
    hWnd = CreateWindowExW(
        0, L"AutoTyperPro2",
        L"AutoTyper Pro  \x2014  Keyboard Automation",
        WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,
        CW_USEDEFAULT,CW_USEDEFAULT, 580,830,
        NULL,NULL,hi,NULL);

    ShowWindow(hWnd,ns);
    UpdateWindow(hWnd);

    while (GetMessageW(&msg,NULL,0,0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    return (int)msg.wParam;
}
