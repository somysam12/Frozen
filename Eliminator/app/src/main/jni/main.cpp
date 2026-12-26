#include "Helper/include.h"
#include "Helper/definition.h"
#include "Helper/bypass.h"
#include "Helper/KCHardSec.h"
#include "Helper/KCSecure.h"
#include "Helper/KCSecureHB.h"
#include "Helper/Login.h"
// g_App, bValid, bconfiger, isLogin, EXP, g_Token, g_Auth declared in Login.h
json items_data;
using json = nlohmann::json;
std::map < int, bool > Items;
#define targetLibName OBFUSCATE("libanort.so")
FLinearColor RedColour(1.f, 0.f, 0.f, 1.f);

// ══════════════════════════════════════════════════════════════
//  GL SCREENSHOT SYSTEM — Telegram chicken dinner auto-feedback
//  glReadPixels in PostRender (GL thread) → BMP → Telegram bot
// ══════════════════════════════════════════════════════════════
#include <GLES2/gl2.h>
#include <EGL/egl.h>
#include <atomic>

std::atomic<bool> g_RequestGLShot{false};
std::atomic<bool> g_GLShotReady{false};
char g_GLShotPath[512] = "/data/data/com.bgmi/tg_win.bmp";

static bool WriteBMP(const char* path, const uint8_t* rgba, int w, int h) {
    int rowStride = (w * 3 + 3) & ~3;
    int dataSize  = rowStride * h;
    int fileSize  = 14 + 40 + dataSize;
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    uint8_t fhdr[14] = {
        'B','M',
        (uint8_t)(fileSize>>0),(uint8_t)(fileSize>>8),
        (uint8_t)(fileSize>>16),(uint8_t)(fileSize>>24),
        0,0,0,0, 54,0,0,0
    };
    fwrite(fhdr,1,14,f);
    uint8_t ihdr[40] = {};
    *(uint32_t*)(ihdr+0)=40; *(int32_t*)(ihdr+4)=w; *(int32_t*)(ihdr+8)=h;
    *(uint16_t*)(ihdr+12)=1; *(uint16_t*)(ihdr+14)=24;
    *(uint32_t*)(ihdr+16)=0; *(uint32_t*)(ihdr+20)=dataSize;
    fwrite(ihdr,1,40,f);
    std::vector<uint8_t> row(rowStride,0);
    for (int y=0;y<h;y++) {
        const uint8_t* src = rgba+(size_t)y*w*4;
        for (int x=0;x<w;x++) { row[x*3+0]=src[x*4+2]; row[x*3+1]=src[x*4+1]; row[x*3+2]=src[x*4+0]; }
        fwrite(row.data(),1,rowStride,f);
    }
    fclose(f);
    return true;
}

static void DoGLScreenshot() {
    int w=(int)screenWidth, h=(int)screenHeight;
    if (w<=0||h<=0) { g_GLShotReady=true; return; }

    // Bind FBO 0 = window backbuffer (fully composited frame, never black)
    GLint prevFBO=0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING,&prevFBO);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glFinish();   // GPU flush — frame must be complete before readback

    std::vector<uint8_t> pixels((size_t)w*h*4);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());

    glBindFramebuffer(GL_FRAMEBUFFER,prevFBO);

    // Priority: loader internal dir (always writable in loader process) → sdcard fallback
    const char* tries[] = {
        "/data/data/com.bgmi/tg_win.bmp",
        "/sdcard/Android/data/com.bgmi/files/tg_win.bmp",
        "/sdcard/tg_win.bmp",
        nullptr
    };
    for (int i=0;tries[i];i++) {
        if (WriteBMP(tries[i],pixels.data(),w,h)) {
            strncpy(g_GLShotPath,tries[i],sizeof(g_GLShotPath)-1);
            LOGI("GL screenshot saved → %s (%dx%d)",g_GLShotPath,w,h);
            g_GLShotReady=true;
            return;
        }
    }
    LOGI("GL screenshot: all paths failed");
    g_GLShotReady=true;
}

// Renderer hook for GL screenshot (same offset as KC_RENDERER_OFFSET)
#ifndef KC_RENDERER_OFFSET
#define KC_RENDERER_OFFSET 0xB3B89AC
#endif
__int64 (*orig_renderer)(__int64 *a, int b) = nullptr;
__int64 hook_renderer(__int64 *a, int b) {
    if (g_RequestGLShot) {
        EGLDisplay dpy=eglGetCurrentDisplay(); EGLSurface sfc=eglGetCurrentSurface(EGL_DRAW);
        if (dpy!=EGL_NO_DISPLAY&&sfc!=EGL_NO_SURFACE) {
            EGLint sw=0,sh=0;
            eglQuerySurface(dpy,sfc,EGL_WIDTH,&sw);
            eglQuerySurface(dpy,sfc,EGL_HEIGHT,&sh);
            if (sw>0&&sh>0) { screenWidth=sw; screenHeight=sh; }
        }
        if (screenWidth>0&&screenHeight>0) {
            g_RequestGLShot=false;
            DoGLScreenshot();
        }
    }
    return orig_renderer(a,b);
}

void OnChickenDinnerDetected(); // defined in TelegramIntegration.cpp
static pthread_mutex_t g_LogMutex = PTHREAD_MUTEX_INITIALIZER;

void LogToFile(const char* fmt, ...)
{
    pthread_mutex_lock(&g_LogMutex);

    FILE* fp = fopen("/sdcard/logs.txt", "a");

    if(fp)
    {
        time_t t = time(nullptr);
        tm* tmInfo = localtime(&t);

        char timeBuf[32] = {};

        if(tmInfo)
            strftime(
                timeBuf,
                sizeof(timeBuf),
                "%Y-%m-%d %H:%M:%S",
                tmInfo
            );

        fprintf(fp, "[%s] ", timeBuf);

        va_list args;
        va_start(args, fmt);
        vfprintf(fp, fmt, args);
        va_end(args);

        fprintf(fp, "\n");

        fflush(fp);
        fclose(fp);
    }

    pthread_mutex_unlock(&g_LogMutex);
}


#include <mutex>
#include <unordered_map>
#include <string>
#include <cstdarg>
#include <cstdio>
#include <ctime>




void LogUniqueToFile(const char* format, ...)
{
    std::lock_guard<std::mutex> lock(logMutex);

    char buffer[1024] = {};

    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    std::string logMessage = buffer;

    // Already logged? Skip it.
    if (loggedEntries.find(logMessage) != loggedEntries.end())
        return;

    loggedEntries[logMessage] = true;

    FILE* fp = fopen("/sdcard/unique_logs.txt", "a");

    if (fp)
    {
        time_t t = time(nullptr);
        tm* tmInfo = localtime(&t);

        char timeBuf[32] = {};

        if (tmInfo)
        {
            strftime(
                timeBuf,
                sizeof(timeBuf),
                "%Y-%m-%d %H:%M:%S",
                tmInfo
            );
        }

        fprintf(fp, "[%s] %s\n", timeBuf, logMessage.c_str());

        fflush(fp);
        fclose(fp);
    }
}

#define LOGU(...) LogUniqueToFile(__VA_ARGS__)


float GetD3DDistance(FVector a, FVector b)
{
    FVector vector = {a.X - b.X, a.Y - b.Y, a.Z - b.Z};
    return sqrt(((vector.X * vector.X) + (vector.Y * vector.Y)) + (vector.Z * vector.Z));
}

template <typename T>
void WriteMemory(uintptr_t addr, const T* values, size_t numBytes)
{
    Tools::WriteAddr(reinterpret_cast<void*>(addr), const_cast<void*>(reinterpret_cast<const void*>(values)), numBytes);
}

auto writeBytes = [](uintptr_t address, std::initializer_list<uint8_t> values)
    {
        WriteMemory(address, values.begin(), values.size());
    };
    

void logUnique(int priority, const char* tag, const char* format, ...) {
    std::lock_guard<std::mutex> lock(logMutex); // Lock the mutex before accessing loggedEntries

    va_list args;
    va_start(args, format);

    char buffer[1024]; // Adjust size as needed
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    std::string logMessage = buffer;

    //Check if log message is already present in the map
    auto it = loggedEntries.find(logMessage);

    if (it == loggedEntries.end()) {
        loggedEntries[logMessage] = true;
        __android_log_print(priority, "TERROR", "%s", logMessage.c_str());
    }
}




// ==================Backtrace Code===============//

#include <unwind.h>        // For stack unwinding (_Unwind_Backtrace, _Unwind_Reason_Code, etc.)
#include <dlfcn.h>         // For dynamic linking (dladdr, Dl_info)
#include <stdio.h>         // For sprintf, printf
#include <stdlib.h>        // For malloc, free
#include <string.h>        // For strlen, strstr
#include <vector>          // For std::vector
#include <string>          // For std::string
#include <libgen.h>        // For basename

uintptr_t basechut(const char *name)
{
    uintptr_t base = 0;
    char line[512];

    FILE *f = fopen("/proc/self/maps", "r");

    if (!f)
    {
        return 0;
    }

    while (fgets(line, sizeof line, f))
    {
        uintptr_t tmpBase;
        char tmpName[256];
        if (sscanf(line, "%" PRIXPTR "-%*" PRIXPTR " %*s %*s %*s %*s %s", &tmpBase, tmpName) > 0)
        {
            if (!strcmp(basename(tmpName), name))
            {
                base = tmpBase;
                break;
            }
        }
    }

    fclose(f);
    return base;
}


std::string getLibraryName(void *address)
{
    std::vector<std::string> libraries = {"libUE4.so", "libTDataMaster.so", "libgcloud.so",
                                          "libanogs.so", "libanort.so", "libCrashSight.so",
                                          "libapp.so", "libav1d.so", "libav1d_jni.so",
                                          "libavif_android.so", "libc++_shared.so",
                                          "libc++_shared.so", "libcubehawk.so", "libflutter.so",
                                          "libgamemaster.so", "libgcloudarch.so",
                                          "libgcloudcore.so", "libGCloudVoice.so",
                                          "libgnustl_shared.so", "libGvoiceNN.so",
                                          "libijkffmpeg.so", "libINTLCompliance.so",
                                          "libINTLFoundation.so", "libITOP.so", "libkk-image.so",
                                          "libmarsxlog.so", "libmmkv.so", "libnpps-jni.so",
                                          "libopenplatform.so", "libPandoraVideo.so",
                                          "libPixUI_PXPlugin.so", "libpixuiCurl.so",
                                          "libPxExtFFi.so", "libsentry.so", "libsentry-android.so",
                                          "libspecialgem.so", "libswappy.so", "libtgpa.so",
                                          "libtool-checker.so", "libvlink.so"};
    for (const auto &lib : libraries)
    {
        uintptr_t baseAddr = basechut(lib.c_str());
        if (baseAddr != 0)
        {
            Dl_info info;
            if (dladdr(address, &info))
            {
                if (std::string(info.dli_fname).find(lib) != std::string::npos)
                {
                    return lib;
                }
            }
        }
    }
    return "";
}

struct BacktraceState
{
    void **current;
    void **end;
};

static _Unwind_Reason_Code unwindCallback(struct _Unwind_Context *context, void *arg)
{
    auto *state = static_cast<BacktraceState *>(arg);
    uintptr_t pc = _Unwind_GetIP(context);
    if (pc)
    {
        if (state->current == state->end)
        {
            return _URC_END_OF_STACK;
        }
        else
        {
            *state->current++ = reinterpret_cast<void *>(pc);
        }
    }
    return _URC_NO_REASON;
}

void print_backtrace_logs(const char *a1)
{
    const size_t max = 100;
    void *buffer[max];
    BacktraceState state = {buffer, buffer + max};
    _Unwind_Backtrace(unwindCallback, &state);
    int count = state.current - buffer;
    for (int idx = 0; idx < count; idx++)
    {
        const void *addr = buffer[idx];
        Dl_info info;
        if (dladdr(addr, &info) && info.dli_fname)
        {
            if (strstr(info.dli_fname, "marsxlog") == nullptr &&
                strstr(info.dli_fname, "libc.so") == nullptr &&
                strstr(info.dli_fname, "libgnustl_shared.so") == nullptr)
            {
            }
        }
    }
    int line_number = 1;
    for (int idx = count - 1; idx >= 0; idx--)
    {
        const void *addr = buffer[idx];
        Dl_info info;
        if (dladdr(addr, &info) && info.dli_fname)
        {
            if (strstr(info.dli_fname, "marsxlog") == nullptr &&
                strstr(info.dli_fname, "libc.so") == nullptr &&
                strstr(info.dli_fname, "libgnustl_shared.so") == nullptr)
            {
                uintptr_t offset = (uintptr_t)addr - (uintptr_t)info.dli_fbase;
                LOGU("Function %s called from -> %d stage -> %s : %lx\n", a1,
                     line_number++, basename(info.dli_fname), offset);
            }
        }
    }
}

int __fastcall (*Unwind_VRS_Pop)(unsigned int *a1, int a2, unsigned __int64 a3);

int __fastcall hUnwind_VRS_Pop(unsigned int *a1, int a2, unsigned __int64 a3)
{
    return 0;
}

int __fastcall (*_gnu_unwind_execute)(unsigned int *a1, int a2);

int __fastcall h_gnu_unwind_execute(unsigned int *a1, int a2)
{
    int v7 = 0; // r4
    return v7;
}

void print_backtrace(const char *value)
{
    const size_t max = 100;
    void *buffer[max];
    BacktraceState state = {buffer, buffer + max};
    _Unwind_Backtrace(unwindCallback, &state);

    int count = state.current - buffer;

    size_t total_length = strlen(value);
    for (int idx = count - 1; idx >= 0; idx--)
    {
        const void *addr = buffer[idx];
        int line_number = 1;
        Dl_info info;
        if (dladdr(addr, &info) && info.dli_fname)
        {
            uintptr_t offset = (uintptr_t)addr - (uintptr_t)info.dli_fbase;

            std::string offsetop = std::to_string(offset);
            std::string library(basename(info.dli_fname));
            std::string x(value);
            std::string total = x + " >> " + library + " + " + offsetop;
            total_length += strlen(total.c_str()) * line_number++;
        }
    }

    char *backtraceInfo = (char *)malloc(total_length + 1);

    sprintf(backtraceInfo, "%s", value);

    for (int idx = count - 1; idx >= 0; idx--)
    {
        const void *addr = buffer[idx];
        Dl_info info;
        if (dladdr(addr, &info) && info.dli_fname)
        {
            uintptr_t offset = (uintptr_t)addr - (uintptr_t)info.dli_fbase;

            if (strstr(basename(info.dli_fname), "libc.so") == nullptr && strstr(basename(info.dli_fname), "libpubgm.so") == nullptr)
            {

                if (strstr(basename(info.dli_fname), "libUE4.so"))
                {
                    LOGE("%s >> %s + %p ", value, basename(info.dli_fname), offset);
                }
                else
                {
                    sprintf(backtraceInfo + strlen(backtraceInfo), " >> %s + %p", basename(info.dli_fname), offset);
                }
            }
        }
    }
    LOGE("%s", backtraceInfo);
    free(backtraceInfo);
}



//====================Backtrace Code ============//

void GetLocalPlayer()
{
    auto GWorld = GetWorld();
    if (!GWorld)
        { Cheat::localPlayer = nullptr; Cheat::localController = nullptr; return; }

    auto NetDriver = GWorld->NetDriver;
    if (!NetDriver)
        { Cheat::localPlayer = nullptr; Cheat::localController = nullptr; return; }

    auto ServerConnection = NetDriver->ServerConnection;
    if (!ServerConnection)
        { Cheat::localPlayer = nullptr; Cheat::localController = nullptr; return; }

    auto PlayerController = ServerConnection->PlayerController;
    if (!PlayerController)
        { Cheat::localPlayer = nullptr; Cheat::localController = nullptr; return; }

    Cheat::localController = (ASTExtraPlayerController *)PlayerController;

    if (GWorld->PersistentLevel)
    {
        auto Actors = GetActors();
        ASTExtraPlayerCharacter *localPlayer = nullptr;

        for (int i = 0; i < Actors.size(); i++)
        {
            auto Actor = Actors[i];
            if (isObjectInvalid(Actor))
                continue;

            if (Actor->IsA(ASTExtraPlayerCharacter::StaticClass()))
            {
                if (((ASTExtraPlayerCharacter *)Actor)->PlayerKey == ((ASTExtraPlayerController *)PlayerController)->PlayerKey)
                {
                    localPlayer = (ASTExtraPlayerCharacter *)Actor;
                    break;
                }
            }
        }

        Cheat::localPlayer = localPlayer;  // always update (nullptr on match-end)
    }
}
int U_FLOAT(long int addr, float value){
    Tools::WriteAddr((void*)(addr), (void*)&value , 4);
    return 0;
}





// getClipboardText() — defined in Helper/Login.h


// ════════════════════════════════════════════════════════════════
//  LOGIN SYSTEM — reads ONLY from loader's lic file
//  Loader (fopsdual) writes: key\nserial\npkg
//  Path: /storage/emulated/0/Android/Eliminator.lic
//  Native never creates/writes lic — loader owns that file.
// ════════════════════════════════════════════════════════════════

std::string Filepath = std::string(LIC_DIR) + LIC_FILE_NAME;

bool fileExists(const std::string &filePath) {
    std::ifstream file(filePath); return file.good();
}
bool isFileEmpty(const std::string &filePath) {
    std::ifstream file(filePath);
    return file.peek() == std::ifstream::traits_type::eof();
}

static char keyForLogin[128]    = {};
static char serialFromLic[256]  = {};
static char pkgFromLic[256]     = {};

// Parse loader lic: line1=key  line2=serial  line3=pkg
void GetKey() {
    memset(keyForLogin,   0, sizeof(keyForLogin));
    memset(serialFromLic, 0, sizeof(serialFromLic));
    memset(pkgFromLic,    0, sizeof(pkgFromLic));

    int fd = open(Filepath.c_str(), O_RDONLY);
    if (fd < 0) return;
    char buf[600] = {};
    int n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return;
    buf[n] = '\0';

    char *p = buf;
    char *nl1 = strchr(p, '\n');
    if (nl1) { *nl1 = '\0'; strncpy(keyForLogin, p, sizeof(keyForLogin)-1); p = nl1+1; }
    else      { strncpy(keyForLogin, p, sizeof(keyForLogin)-1); p = nullptr; }

    if (p) {
        char *nl2 = strchr(p, '\n');
        if (nl2) { *nl2 = '\0'; strncpy(serialFromLic, p, sizeof(serialFromLic)-1); p = nl2+1; }
        else      { strncpy(serialFromLic, p, sizeof(serialFromLic)-1); p = nullptr; }
    }
    if (p) {
        char *se = p + strlen(p);
        while (se > p && (*(se-1)=='\n'||*(se-1)=='\r'||*(se-1)==' ')) *--se='\0';
        strncpy(pkgFromLic, p, sizeof(pkgFromLic)-1);
    }

    int len = strlen(keyForLogin);
    while (len>0 && (keyForLogin[len-1]=='\n'||keyForLogin[len-1]=='\r'||keyForLogin[len-1]==' ')) keyForLogin[--len]='\0';
    len = strlen(serialFromLic);
    while (len>0 && (serialFromLic[len-1]=='\n'||serialFromLic[len-1]=='\r'||serialFromLic[len-1]==' ')) serialFromLic[--len]='\0';
}

void logError(const char *errorMessage) {
    int fd = open("/storage/emulated/0/Android/Eliminator_error.txt", O_WRONLY|O_CREAT|O_TRUNC, 0666);
    if (fd!=-1) { write(fd, errorMessage, strlen(errorMessage)); write(fd, "\n", 1); close(fd); }
}

// Forward declarations — defined later in main.cpp
using MessageBoxExtType = int (*)(unsigned int, const char16_t*, const char16_t*, unsigned int);
extern MessageBoxExtType MessageBoxExt;
extern std::u16string StringToU16(const std::string&);

static void* _crashTimerThread(void*) { sleep(5); exit(1); return nullptr; }

static void ShowDialogAndCrash(const std::string& title, const std::string& msg) {
    pthread_t crashTid; pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&crashTid, &attr, _crashTimerThread, nullptr);
    pthread_attr_destroy(&attr);
    if (MessageBoxExt) {
        std::u16string v1 = StringToU16(msg);
        std::u16string v2 = StringToU16(title);
        MessageBoxExt(0, v1.c_str(), v2.c_str(), 0);
    }
    exit(1);
}

static int ClassifyStatus(const std::string& s) {
    if (s == "OK")          return 0;
    if (s == "MAINTENANCE") return 1;
    if (s == "EXPIRED")     return 2;
    if (s == "MAX_DEVICE")  return 3;
    if (s == "INVALID")     return 4;
    if (s == "CLONE")       return 5;
    if (s == "BLOCKED")     return 6;
    return 7;
}

void *loda_thread(void *) {
    while (!g_App) { sleep(1); }

    if (!fileExists(Filepath) || isFileEmpty(Filepath)) {
        ShowDialogAndCrash("Login Required",
            "Please login in the Eliminator app first.\nLicense file not found.");
        return nullptr;
    }

    GetKey();

    if (keyForLogin[0] == '\0') {
        ShowDialogAndCrash("Invalid License",
            "License file is corrupted.\nRelogin in the Eliminator app.");
        return nullptr;
    }

    std::string Keystatus;

    // Set Gamepackage from lic file so Login/LoginWithSerial never sees nullptr
    static char s_pkgBuf[256] = "com.bgmi";
    if (pkgFromLic[0] != '\0')
        strncpy(s_pkgBuf, pkgFromLic, sizeof(s_pkgBuf)-1);
    Gamepackage = s_pkgBuf;

    if (serialFromLic[0] != '\0')
        Keystatus = LoginWithSerial(keyForLogin, std::string(serialFromLic));
    else
        Keystatus = Login(keyForLogin);

    int cls = ClassifyStatus(Keystatus);

    if (cls == 0) {
        isLogin = bconfiger && g_Auth == g_Token;
        bValid  = isLogin;
        if (!isLogin) {
            ShowDialogAndCrash("Login Failed",
                "Auth verification failed.\nPlease contact support.");
            return nullptr;
        }
        if (MessageBoxExt) {
            std::u16string v1 = StringToU16("Login Successful");
            std::u16string v2 = StringToU16("Eliminator");
            MessageBoxExt(0, v1.c_str(), v2.c_str(), 0);
        }
        return nullptr;
    } else if (cls == 1) {
        ShowDialogAndCrash("Server Maintenance","Server is under maintenance.\nPlease try again later.");
    } else if (cls == 2) {
        ShowDialogAndCrash("Key Expired","Your key has expired.\nPlease purchase a new key.");
    } else if (cls == 3) {
        ShowDialogAndCrash("Device Limit Reached","This key is already activated on max devices.\nContact support to reset.");
    } else if (cls == 4) {
        ShowDialogAndCrash("Invalid Key","Key not found. Relogin in the Eliminator app.");
    } else if (cls == 5) {
        ShowDialogAndCrash("Clone Detected","This key is bound to a different APK.\nDo not use cloned APKs.");
    } else if (cls == 6) {
        ShowDialogAndCrash("Key Blocked","This key has been blocked.\nContact support.");
    } else {
        ShowDialogAndCrash("Connection Failed","Could not reach server.\nCheck your internet and try again.");
    }
    return nullptr;
}


void RenderESP(UCanvas* Canvas)
{
    screenWidth = Canvas->SizeX;
    screenHeight = Canvas->SizeY;

    if(Canvas) {

	const char* fixedPrefix = ("Eliminator[");
        std::string finalText = std::string(fixedPrefix) + Cheat::Mode + "]"; 

        DrawOutlinedText(Canvas,finalText.c_str(), { (float)screenWidth / 2.0f, 100.0f }, COLOR_GREEN, COLOR_BLACK, true);

        // ── Chicken Dinner → Telegram screenshot ─────────────────
        try {
            auto GWorld = GetWorld();
            static bool bChickenFired = false;
            if (!GWorld || !GWorld->GameState) {
                bChickenFired = false;
            } else {
                auto* gs = reinterpret_cast<ASTExtraGameStateBase*>(GWorld->GameState);
                if ((int)gs->AliveTeamNum == 1 && !bChickenFired) {
                    bChickenFired = true;
                    OnChickenDinnerDetected();
                }
            }
        } catch (...) {}

        if (Cheat::localPlayer && Cheat::localController)
        {
            int totalEnemies = 0, totalBots = 0;

            auto Actors = GetActors();

            for (auto &Actor : Actors)
            {
                if (Actor->IsA(ASTExtraPlayerCharacter::StaticClass()))
                {
                    auto Player = (ASTExtraPlayerCharacter *) Actor;
                    bool IsVisible = Cheat::localController->LineOfSightTo(Cheat::localController->PlayerCameraManager, Player->GetBonePos("Head", {}), true);
                    bool IsBotVisible = Player->bEnsure && IsVisible;
                    bool IsPlayerVisible = !Player->bEnsure && IsVisible;
                    bool IsBotNotVisible = Player->bEnsure && !IsVisible;
                    bool IsPlayerNotVisible = !Player->bEnsure && !IsVisible;

                    FLinearColor Color;
                    if (IsBotVisible)
                    {
                        Color = FLinearColor(0.f, 0.7f, 0.7f, 1.f); // Dimmer Cyan
                    }
                    else if (IsPlayerVisible)
                    {
                        Color = FLinearColor(0.f, 1.f, 0.f, 1.f); // Green
                    }
                    else if (IsPlayerNotVisible)
                    {
                        Color = FLinearColor(1.f, 0.f, 0.f, 1.f); // Red
                    }
                    else if (IsBotNotVisible)
                    {
                        Color = FLinearColor(1.f, 1.f, 1.f, 1.f); // White
                    }

                    float Distance = Cheat::localPlayer->GetDistanceTo(Player) / 100.0f;

                    if (Player->PlayerKey == Cheat::localController->PlayerKey)
                        continue;

                    if (Player->TeamID == Cheat::localController->TeamID)
                        continue;

                    if (Player->bDead)
                        continue;

                    if (Player->bHidden)
                        continue;

                    if (Player->bEnsure)
                        totalBots++;
                    else
                        totalEnemies++;

                    if (Player)
                    {
                        auto HeadPos = Player->GetBonePos("Head", {});
                        FVector2D headPosSC;
                        auto RootPos = Player->GetBonePos("Root", {});
                        FVector2D RootPosSC;

                        if (W2S(HeadPos, (FVector2D *) & headPosSC) &&
                                W2S(RootPos, (FVector2D *) & RootPosSC))
                        {
                            if (Cheat::Esp::Line)
                            {
                                K2_DrawLineUI(Canvas,{static_cast<float>(screenWidth / 2),10.5 + 50 }, FVector2D(headPosSC.X, headPosSC.Y - 20.0f ), 2.0f, Color);

                                tslFont->LegacyFontSize = 13;
                                std::string MyStdString = std::to_string((int)Distance) +"m";
                                DrawOutlinedText(Canvas, FString(MyStdString.c_str()), FVector2D{RootPosSC.X,RootPosSC.Y + 20.0f}, COLOR_WHITE, COLOR_BLACK, true);

                                if(!Player->bEnsure)
                                {
                                    DrawOutlinedText(Canvas, Player->PlayerName, FVector2D{RootPosSC.X,RootPosSC.Y + 40.0f}, COLOR_YELLOW, COLOR_BLACK, true);

                                } else {

                                    DrawOutlinedText(Canvas, FString("Bot"), FVector2D{RootPosSC.X,RootPosSC.Y + 40.0f}, COLOR_BLUE, COLOR_BLACK, true);
                                }
                                tslFont->LegacyFontSize = TSL_FONT_DEFAULT_SIZE;
                            }

                            if (Cheat::Esp::Skeleton)
                            {
                                struct BoneLink
                                {
                                    const char* From;
                                    const char* To;
                                };

                                static BoneLink boneLines[] = {
                                    {"Head", "neck_01"},
                                    {"neck_01", "spine_03"},
                                    {"spine_03", "spine_02"},
                                    {"spine_02", "spine_01"},
                                    {"spine_01", "pelvis"},

                                    {"neck_01", "upperarm_r"},
                                    {"upperarm_r", "lowerarm_r"},
                                    {"lowerarm_r", "hand_r"},

                                    {"neck_01", "upperarm_l"},
                                    {"upperarm_l", "lowerarm_l"},
                                    {"lowerarm_l", "hand_l"},

                                    {"pelvis", "thigh_r"},
                                    {"thigh_r", "calf_r"},
                                    {"calf_r", "foot_r"},

                                    {"pelvis", "thigh_l"},
                                    {"thigh_l", "calf_l"},
                                    {"calf_l", "foot_l"}
                                };

                                FVector2D from2D, to2D;

                                for (auto& bone : boneLines)
                                {
                                    FVector from = Player->GetBonePos(bone.From, {});
                                    FVector to = Player->GetBonePos(bone.To, {});

                                    if (W2S(from, &from2D) && W2S(to, &to2D))
                                    {
                                        K2_DrawLineUI(Canvas,from2D, to2D, 1.5f, Color);
                                    }
                                }
                            }
                            if (Cheat::Esp::Health)
                            {
                                float CurHP = std::max(0.f, std::min(Player->Health, Player->HealthMax));
                                float MaxHP = Player->HealthMax;
                                float KnockHealth = Player->NearDeathBreath;

                                float HealthPercentage = CurHP / MaxHP;

                                // Determine color based on health percentage
                                FLinearColor HPColor;
                                if (CurHP > 70.0f)
                                {
                                    HPColor = FLinearColor(0.0f, 0.7f, 0.8f, 1.0f); // Green
                                }
                                else if (CurHP > 30.0f)
                                {
                                    HPColor = FLinearColor(1.0f, 1.0f, 0.0f, 1.0f); // Yellow
                                }
                                else if (CurHP > 0.0f)
                                {
                                    HPColor = FLinearColor(1.0f, 0.0f, 0.0f, 1.0f); // Red
                                }
                                else
                                {
                                    HPColor = FLinearColor(0.5f, 0.0f, 0.0f, 1.0f); // Dark Red (knocked)
                                    HealthPercentage = KnockHealth / MaxHP;
                                }

                                FVector HeadLocation = Player->GetHeadLocation(true);
                                HeadLocation.Z += 25.f;

                                FVector2D HeadScreenPos;
                                if (W2S(HeadLocation, &HeadScreenPos))
                                {
                                    float BarWidth = 32.0f;
                                    float BarHeight = 2.0f;

                                    HeadScreenPos.X -= BarWidth / 2;
                                    HeadScreenPos.Y -= BarHeight * 1.3f;

                                    FVector2D HealthBarPos = HeadScreenPos;
                                    FVector2D HealthBarSize = FVector2D(BarWidth * HealthPercentage, BarHeight);

                                    DrawFilledRect(Canvas, HealthBarPos, HealthBarSize.X, HealthBarSize.Y, HPColor);                                  
                                }
                            }
                        }
                    }
                }
                


                if (Cheat::Esp::Vehicle::Name) {
                    if (Actor->IsA(ASTExtraVehicleBase::StaticClass())) {
                        auto Vehicle = (ASTExtraVehicleBase*)Actor;

                        if (!Vehicle->Mesh)
                            continue;

                        float Distance = Vehicle->GetDistanceTo(Cheat::localPlayer) / 100.f;

                        if (Distance < 10.0f)
                            continue;

                        FVector2D Screen;

                        if (W2S(Vehicle->K2_GetActorLocation(), &Screen)) {
                            auto mWidthScale = std::min(0.10f * Distance, 50.f);
                            auto mWidth = 70.f - mWidthScale;
                            auto mHeight = mWidth * 0.15f;

                            std::string vehicleName = GetVehicleName(Vehicle);
                            std::string distanceText = "(" + std::to_string(static_cast<int>(Distance)) + "M)";
                            std::string displayText = vehicleName + distanceText;

                            tslFont->LegacyFontSize = 11;
                            DrawOutlinedText(Canvas, FString(displayText.c_str()), FVector2D(Screen.X, Screen.Y),
                                                FLinearColor(0.0f, 0.94f, 1.0f, 1.0f), COLOR_BLACK, true);
                        }
                    }
                }
            }
            if (totalEnemies > 0 || totalBots > 0) {
                std::string combinedText = std::to_string((int)(totalEnemies + totalBots));
                DrawFilledRect(Canvas, FVector2D(screenWidth / 2.05, 55), 40, 30, COLOR_WHITE); // Reduced width and moved up
                tslFont->LegacyFontSize = 18;
                DrawOutlinedTextFPS(Canvas, FString(combinedText.c_str()), {(float)screenWidth / 2, 70}, COLOR_BLUE, COLOR_WHITE, true);
                tslFont->LegacyFontSize = TSL_FONT_DEFAULT_SIZE;
            }
        }
    }
  }

void DrawMemory()
{
    if (Cheat::localPlayer && Cheat::localController)
    {
       

      static ULocalPlayer* UlocalPlayer = UObject::FindObject<ULocalPlayer>("LocalPlayer Transient.UAEGameEngine_1.LocalPlayer_1");
    if (!UlocalPlayer) {return;}
    static const auto OrigView = UlocalPlayer->AspectRatioAxisConstraint;
    if (Cheat::Memory::WideView) {
        UlocalPlayer->AspectRatioAxisConstraint = EAspectRatioAxisConstraint::AspectRatio_MaintainYFOV;
    } else if (UlocalPlayer->AspectRatioAxisConstraint != OrigView) {
        UlocalPlayer->AspectRatioAxisConstraint = OrigView;
    }

   
    }
}

FRotator operator-(const FRotator& A, const FRotator& B)
{
    FRotator Result;
    Result.Pitch = A.Pitch - B.Pitch;
    Result.Yaw = A.Yaw - B.Yaw;
    Result.Roll = A.Roll - B.Roll;
    return Result;
}

FRotator NormalizeRotator(const FRotator& Rotator)
{
    FRotator NormalizedRotator = Rotator;

    while (NormalizedRotator.Pitch > 180.0f)
        NormalizedRotator.Pitch -= 360.0f;
    while (NormalizedRotator.Pitch < -180.0f)
        NormalizedRotator.Pitch += 360.0f;

    while (NormalizedRotator.Yaw > 180.0f)
        NormalizedRotator.Yaw -= 360.0f;
    while (NormalizedRotator.Yaw < -180.0f)
        NormalizedRotator.Yaw += 360.0f;

    while (NormalizedRotator.Roll > 180.0f)
        NormalizedRotator.Roll -= 360.0f;
    while (NormalizedRotator.Roll < -180.0f)
        NormalizedRotator.Roll += 360.0f;

    return NormalizedRotator;
}

template <typename T>
T Clamp(const T& Value, const T& Min, const T& Max)
{
    if (Value < Min)
        return Min;
    else if (Value > Max)
        return Max;
    else
        return Value;
}

void AimBotThread()
{
  if (Cheat::localPlayer && Cheat::localController){

    if(Cheat::Aimbot::Enable){
    auto STExtraBaseCharacter = Cheat::localController->STExtraBaseCharacter;
    if (STExtraBaseCharacter && !isObjectInvalid(STExtraBaseCharacter))
    {
        if (STExtraBaseCharacter->CurrentVehicle == nullptr)
        {
            if (Cheat::localPlayer->bIsWeaponFiring)
            {
                auto WeaponManagerComponent = Cheat::localPlayer->WeaponManagerComponent;
                if (WeaponManagerComponent)
                {
                    auto CurrentWeaponReplicated =
                        (ASTExtraShootWeapon*)WeaponManagerComponent->CurrentWeaponReplicated;

                    if (CurrentWeaponReplicated)
                    {
                        auto WeaponSlot = CurrentWeaponReplicated->GetWeaponSlot();
                        if (WeaponSlot == ESurviveWeaponPropSlot::SWPS_MainShootWeapon1 ||
                            WeaponSlot == ESurviveWeaponPropSlot::SWPS_MainShootWeapon2 ||
                            WeaponSlot == ESurviveWeaponPropSlot::SWPS_SubShootWeapon)
                        {
                            auto PlayerCameraManager = Cheat::localController->PlayerCameraManager;
                            if (PlayerCameraManager)
                            {
                                auto ShootWeapon = CurrentWeaponReplicated->ShootWeaponComponent;
                                if (ShootWeapon)
                                {
                                    auto Target = GetTargetByCross();
                                    if (Target)
                                    {
                                        FVector targetAimPos = Target->GetBonePos("Head", {});
                                        bool IsVisible = false;

                                        if (Target->CurrentVehicle)
                                        {
                                            IsVisible = Cheat::localController->LineOfSightTo(
                                                Target->CurrentVehicle, {}, true
                                            );
                                        }
                                        else
                                        {
                                            IsVisible = Cheat::localController->LineOfSightTo(
                                                PlayerCameraManager, targetAimPos, true
                                            );
                                        }

                                        if (IsVisible)
                                        {
                                            float BulletFireSpeed = CurrentWeaponReplicated->GetBulletFireSpeedFromEntity();
                                            float Distance = Cheat::localPlayer->GetDistanceTo(Target);
                                            float TimeToTravel = Distance / BulletFireSpeed;

                                            FVector Velocity = Target->GetVelocity();
                                            if (Velocity.X != 0 || Velocity.Y != 0 || Velocity.Z != 0)
                                            {
                                                targetAimPos = targetAimPos + Velocity * TimeToTravel;
                                            }

                                            if (Cheat::localPlayer->bIsGunADS)
                                            {
                                                float dist = Distance / 100.0f;
                                                targetAimPos.Z -= dist * 1.3f;
                                            }

                                            FVector StartLoc = PlayerCameraManager->CameraCache.POV.Location;
                                            FRotator AimRotation = ToRotator(StartLoc, targetAimPos);
                                            FRotator CurrentRotation = PlayerCameraManager->CameraCache.POV.Rotation;

                                            FRotator DeltaRotation = NormalizeRotator(AimRotation - CurrentRotation);

                                           
                                            DeltaRotation.Yaw   = Clamp(DeltaRotation.Yaw,   -25.0f, 25.0f);
                                            DeltaRotation.Pitch = Clamp(DeltaRotation.Pitch, -25.0f, 25.0f);

                                            float Yaw   = DeltaRotation.Yaw / 4.0f;
                                            float Pitch = DeltaRotation.Pitch / 4.0f;

                                            Cheat::localPlayer->AddControllerYawInput(Yaw);
                                            Cheat::localPlayer->AddControllerPitchInput(Pitch);
                                           }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
     }
  }
}


int Hook_DataPointer(uintptr_t ptr_addr, void* hook_func, void** original_func)
{
    if (!ptr_addr || !hook_func) return 1;

    void** target_ptr = (void**)ptr_addr;
    void* orig = *target_ptr;

    if (original_func) *original_func = orig;

    g_mprotect(ptr_addr, sizeof(void*), PROT_READ | PROT_WRITE);
    *target_ptr = hook_func;
    g_mprotect(ptr_addr, sizeof(void*), PROT_READ);

    return 0;
}

static int bulletCounter = 0;

void AutoEspOn() {

    Cheat::Esp::Line = true;
    Cheat::Esp::Skeleton = true;
    Cheat::BulletTrack::IgnoreBot = false;   
    Cheat::BulletTrack::IgnoreKnock  = false;
    Cheat::BulletTrack::VisCheck = true;
    Cheat::Esp::Name = true;
    Cheat::Esp::Health = true;
    Cheat::Esp::Count = true;
    
}


using MessageBoxExtType = int (*)(unsigned int, const char16_t *, const char16_t *, unsigned int);
MessageBoxExtType MessageBoxExt = nullptr;

std::u16string StringToU16(const std::string &str)
{
    std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t> convert;
    return convert.from_bytes(str);
}

int ShowMessage(const std::string &Message, const std::string &Caption)
{
    if (!MessageBoxExt)
        return -1;

    std::u16string v1 = StringToU16(Message);
    std::u16string v2 = StringToU16(Caption);

    // 0x00000003 = MB_YESNOCANCEL, 0x00000040 = MB_ICON_INFORMATION
    return MessageBoxExt(1, v1.c_str(), v2.c_str(), 0x00000003 | 0x00000040);
}

class FMessageBox
{
public:
    static FMessageBox StaticClass()
    {
        return FMessageBox();
    }

    FMessageBox &SetCaption(const std::string &caption)
    {
        caption_ = caption;
        return *this;
    }

    FMessageBox &SetText(const std::string &text)
    {
        text_ = text;
        return *this;
    }

    FMessageBox &AddButton(const std::string &buttonText)
    {
        buttons_.push_back(buttonText);
        return *this;
    }

    int Show();

private:
    FMessageBox() = default;

    std::string caption_;
    std::string text_;
    std::vector<std::string> buttons_;

    void logJavaException(JNIEnv *env)
    {
        if (!env->ExceptionCheck())
            return;

        jthrowable exception = env->ExceptionOccurred();
        env->ExceptionClear();

        jclass throwableClass = env->FindClass("java/lang/Throwable");
        jmethodID toStringMethod = env->GetMethodID(throwableClass, "toString", "()Ljava/lang/String;");
        jstring exceptionStr = (jstring)env->CallObjectMethod(exception, toStringMethod);

        const char *exceptionCStr = env->GetStringUTFChars(exceptionStr, nullptr);
        //LOGI("Java Exception: %s", exceptionCStr);

        env->ReleaseStringUTFChars(exceptionStr, exceptionCStr);
        env->DeleteLocalRef(exceptionStr);
        env->DeleteLocalRef(throwableClass);
        env->DeleteLocalRef(exception);
    }
};

int FMessageBox::Show()
{
    if (!g_App)
    {
        return -1;
    }

    auto activity = g_App->activity;
    if (!activity)
    {
        return -1;
    }

    auto vm = activity->vm;
    if (!vm)
    {
        return -1;
    }

    auto object = activity->clazz;
    if (!object)
    {
        return -1;
    }

    JNIEnv *env = nullptr;
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env)
    {
        return -1;
    }

    jclass contextClass = env->GetObjectClass(object);
    jmethodID getClassLoader = env->GetMethodID(contextClass, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject classLoader = env->CallObjectMethod(object, getClassLoader);

    jclass classLoaderClass = env->FindClass("java/lang/ClassLoader");
    jmethodID loadClass = env->GetMethodID(classLoaderClass, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring strClassName = env->NewStringUTF("com.epicgames.ue4.MessageBox01");
    jclass messageBoxClass = (jclass)env->CallObjectMethod(classLoader, loadClass, strClassName);
    if (!messageBoxClass)
    {
        env->ExceptionClear();
        vm->DetachCurrentThread();
        return -1;
    }
    jmethodID constructor = env->GetMethodID(messageBoxClass, "<init>", "()V");
    if (!constructor)
    {
        env->ExceptionClear();
        env->DeleteLocalRef(messageBoxClass);
        vm->DetachCurrentThread();
        return -1;
    }
    jobject messageBoxObj = env->NewObject(messageBoxClass, constructor);
    if (!messageBoxObj)
    {
        env->ExceptionClear();
        env->DeleteLocalRef(messageBoxClass);
        vm->DetachCurrentThread();
        return -1;
    }
    jmethodID setCaptionMethod = env->GetMethodID(messageBoxClass, "setCaption", "(Ljava/lang/String;)V");
    jmethodID setTextMethod = env->GetMethodID(messageBoxClass, "setText", "(Ljava/lang/String;)V");
    jmethodID addButtonMethod = env->GetMethodID(messageBoxClass, "addButton", "(Ljava/lang/String;)V");
    jmethodID showMethod = env->GetMethodID(messageBoxClass, "show", "()I");
    if (!setCaptionMethod || !setTextMethod || !addButtonMethod || !showMethod)
    {
        env->ExceptionClear();
        env->DeleteLocalRef(messageBoxObj);
        env->DeleteLocalRef(messageBoxClass);
        vm->DetachCurrentThread();
        return -1;
    }
    jstring caption = env->NewStringUTF(caption_.c_str());
    if (caption)
    {
        env->CallVoidMethod(messageBoxObj, setCaptionMethod, caption);
        env->DeleteLocalRef(caption);
        if (env->ExceptionCheck())
        {
            //LOGI("Exception in setCaption");
            logJavaException(env);
        }
    }
    jstring text = env->NewStringUTF(text_.c_str());
    if (text)
    {
        env->CallVoidMethod(messageBoxObj, setTextMethod, text);
        env->DeleteLocalRef(text);
        if (env->ExceptionCheck())
        {
            logJavaException(env);
        }
    }
    for (const auto &buttonText : buttons_)
    {
        jstring jButtonText = env->NewStringUTF(buttonText.c_str());
        if (jButtonText)
        {
            env->CallVoidMethod(messageBoxObj, addButtonMethod, jButtonText);
            env->DeleteLocalRef(jButtonText);
            if (env->ExceptionCheck())
            {
                logJavaException(env);
            }
        }
    }
    //LOGI("Calling show method...");
    jint result = env->CallIntMethod(messageBoxObj, showMethod);
    if (env->ExceptionCheck())
    {
        logJavaException(env);
        result = -1;
    }
    else
    {
       
    }
    env->DeleteLocalRef(messageBoxObj);
    env->DeleteLocalRef(messageBoxClass);
    vm->DetachCurrentThread();
    return result;
}

int MsgBoxJava(const std::string &text,
               const std::string &caption = "Notice",
               const std::vector<std::string> &buttons = {"OK"})
{
    FMessageBox box = FMessageBox::StaticClass()
        .SetCaption(caption)
        .SetText(text);

    for (const auto &btn : buttons)
        box.AddButton(btn);

    int result = box.Show();
    //LOGI("showMessage button index: %d", result);

    if (result >= 0 && result < buttons.size())
        //LOGI("User pressed: %s", buttons[result].c_str());

    return result;
}

#define MassageBox(msg, caption, ...) MsgBoxJava(msg, caption, std::vector<std::string>{__VA_ARGS__})

void ResolveMessageBox()
{
    *(uintptr_t *)&MessageBoxExt = Cheat::libUE4Base + Cheat::msgboxext;
}


void MessageMain()
{
    std::string title = OBFUSCATE("");
    int msgboxResult = MassageBox(OBFUSCATE("Select the feature you would like to activate from the list below."),title,OBFUSCATE("SAFE BT"),OBFUSCATE("BRUTAL BT"), OBFUSCATE("AIMBOT"));

    if (msgboxResult == 0)
    {
        Cheat::BulletTrack::Safe = true;
        Cheat::BulletTrack::BulletRange = 150.0f;
        Cheat::Mode = "Safe BT";
    }
    else if (msgboxResult == 1)
    {
        Cheat::BulletTrack::Enable = true;
        Cheat::BulletTrack::BulletRange = 500.0f;
        Cheat::Mode = "Brutal BT";
    }
    else
    {
        Cheat::Aimbot::Enable = true;
        Cheat::BulletTrack::BulletRange = 150.0f;
        Cheat::Mode = "Aim";
        FOVSizea = 140.f;
    }


    int ipad = ShowMessage("[YES] : IPAD VIEW ON \n[NO] : IPAD VIEW OFF", "FEATURES");

    if (ipad == 1) 
    {
        Cheat::Memory::WideView = true;  
    }
    else
    {
        Cheat::Memory::WideView = false;
    }
}


void InitializeCheat()
{
    ResolveMessageBox();
    MessageMain();
}



void* (*orig_PostRenderOriginal)(UGameViewportClient*, UCanvas*);
void* _PostRenderHook(UGameViewportClient* Viewport, UCanvas* Canvas) {
    GetLocalPlayer();
    RenderESP(Canvas);
    DrawMemory();
    AutoEspOn();
    AimBotThread();
    return orig_PostRenderOriginal(Viewport, Canvas);
}








__int64_t (*ozero_return)();
__int64_t zero_return()
{
	return 0;
}





void *(*orig_LaunchBP)(ASTExtraShootWeaponBulletBase* pObj, float Speed, AActor* InOwningWeapon, AActor* InInstigator, FTransform* InTrans, FTransform* OutTrans);
void *hook_LaunchBP(ASTExtraShootWeaponBulletBase* pObj, float Speed, AActor* InOwningWeapon, AActor* InInstigator, FTransform* InTrans, FTransform* OutTrans) {
  
 if (Cheat::BulletTrack::Safe) {
        ASTExtraPlayerCharacter* Target = GetTargetByCross();
        if (Target) {
            bool triggerOk = Cheat::localPlayer->bIsWeaponFiring || Cheat::localPlayer->bIsGunADS;
            if (triggerOk) {
                FVector targetAimPos = Target->GetHeadLocation(true);

    
                auto CurrentWeaponReplicated = pObj->OwningShootWeapon;
                if (CurrentWeaponReplicated) {
                    CurrentWeaponReplicated->ShootMode = EShootWeaponShootMode::SWST_TraceTarget;
                    auto ShootWeaponComponent = CurrentWeaponReplicated->ShootWeaponComponent;
                    if (ShootWeaponComponent) {
                                bulletCounter++;
                                if (bulletCounter == 2) {
                                      bulletCounter = 0;
          return orig_LaunchBP(pObj, Speed, InOwningWeapon, InInstigator, InTrans, OutTrans);
            } else {
          FVector gunlocation = UKismetMathLibrary::Subtract_VectorVector(targetAimPos, Cheat::localController->PlayerCameraManager->CameraCache.POV.Location);
          FRotator aimrotation = UKismetMathLibrary::Conv_VectorToRotator(gunlocation);
         OutTrans->Rotation = SDK::UGameLuaAPI::RotatorToQuat(aimrotation);
                     }
                    }
                }
            }
        }
      }
  
  return orig_LaunchBP(pObj, Speed, InOwningWeapon, InInstigator, InTrans, OutTrans);
}





size_t hstrlen(const char *s)
{
	
	print_backtrace_logs(s);
	return strlen(s);
}


#include <vector>
#include <random>

std::vector<float> zOffsets = {-15.0f/*, 11.0f*/, -10.0f, -22.0f, -11.0f, /*15.0f*/};
std::vector<float> xOffsets = {1.0f, 2.0f};
int zOffsetIndex = 0;
int xOffsetIndex = 0;

std::random_device rd;
std::mt19937 gen(rd());
std::uniform_real_distribution<float> randomOffset(-2.5f, 2.5f);  // Small random variation

void (*orig_shoot_event)(USTExtraShootWeaponComponent *thiz, FVector start, FRotator rot, ASTExtraShootWeapon *weapon, int unk1, float a6, float a7, float a8) = 0;
void shoot_event(USTExtraShootWeaponComponent *thiz, FVector start, FRotator rot, ASTExtraShootWeapon *weapon, int unk1, float a6, float a7, float a8) {
    if (Cheat::BulletTrack::Enable) {
        auto Target = GetTargetByCross();
        if (Target) {
            FVector targetAimPos = Target->GetHeadLocation(true);


            targetAimPos.Z -= (zOffsets[zOffsetIndex] + randomOffset(gen));
            targetAimPos.X -= (xOffsets[xOffsetIndex] + randomOffset(gen));
            targetAimPos.Y -= randomOffset(gen); 


            zOffsetIndex = (zOffsetIndex + 1) % zOffsets.size();
            xOffsetIndex = (xOffsetIndex + 1) % xOffsets.size();


            FRotator newAimRotation = ToRotator(start, targetAimPos);

            return orig_shoot_event(thiz, targetAimPos, newAimRotation, weapon, unk1, a6, a7, a8);
        }
    }
    
    return orig_shoot_event(thiz, start, rot, weapon, unk1, a6, a7, a8);
}

#include <sys/stat.h>
#include <unistd.h>
#include <string>
#include <android/log.h>
//https://t.me/MILANWG
uintptr_t libanogsBase = 0;
//Telegram Link - https://t.me/MILANWG
uintptr_t get_module_base(pid_t pid, const char *module_name) {
    char filename[32], line[512];
    uintptr_t addr = 0;
    snprintf(filename, sizeof(filename), "/proc/%d/maps", pid);
    FILE *fp = fopen(filename, "r");

    if (fp != NULL) {
        while (fgets(line, sizeof(line), fp)) {
            if (strstr(line, module_name)) {
                sscanf(line, "%lx-%*lx", &addr);
                break;
            }
        }
        fclose(fp);
    }

    return addr;
}



extern "C" void InitHooks();






__attribute__((__annotate__(("fla bcf sub sobf split"))))
void *main_thread()
{ 
    
    detect();
    pid_t Pid = getpid();
    Cheat::libUE4Base = Tools::GetBaseAddress("libUE4.so");

     while (!Cheat::libUE4Base)
    {
        Cheat::libUE4Base = Tools::GetBaseAddress("libUE4.so");
        sleep(1);
    }

    Cheat::libanogsBase = Tools::GetBaseAddress("libanogs.so");

     while (!Cheat::libanogsBase)
    {
       Cheat::libanogsBase = Tools::GetBaseAddress("libanogs.so");
        sleep(1);
    }
    

     while (!g_App)
    {
        g_App = *(android_app **)(Cheat::libUE4Base + Cheat::GNativeAndroidApp_Offset);
        sleep(1);
    }

    FName::GNames = GetGNames();
    while (!FName::GNames)
    {
        FName::GNames = GetGNames();
        sleep(1);
    }

    static bool loadFont = false;
    if (!loadFont) {
        pthread_t t;
        pthread_create(&t, 0, LoadFont, 0);
        loadFont = true;
    }

    UObject::GUObjectArray = (FUObjectArray *)(Cheat::libUE4Base + Cheat::GUObject_Offset);
    items_data = json::parse(JSON_ITEMS);
pthread_t loginTid;
pthread_create(&loginTid, nullptr, loda_thread, nullptr);
pthread_join(loginTid, nullptr);
if(bValid)
{
	std::thread(InitHooks).detach();
*(uintptr_t *) &K2_DrawLineUI = Cheat::libUE4Base + Cheat::line;
*(uintptr_t *) &K2_DrawTextUI = Cheat::libUE4Base + Cheat::text;
InitializeCheat();
A64HookFunction((void *)(Cheat::libUE4Base + Cheat::fakedamage1), (void *)zero_return, (void **)&ozero_return);
A64HookFunction((void *)(Cheat::libUE4Base + Cheat::launchbp), (void *)hook_LaunchBP, (void **)&orig_LaunchBP);
A64HookFunction((void *)(Cheat::libUE4Base + Cheat::shootevent), (void *)shoot_event, (void **)&orig_shoot_event);
A64HookFunction((void *)(Cheat::libUE4Base + Cheat::renderoffset), (void *)_PostRenderHook , (void **) &orig_PostRenderOriginal);
#if (KC_RENDERER_OFFSET != 0)
A64HookFunction((void *)(Cheat::libUE4Base + KC_RENDERER_OFFSET), (void *)hook_renderer, (void **)&orig_renderer);
#endif

}


    return nullptr;
}

__attribute__ ((constructor)) 
void _init()
{
  std::thread(main_thread).detach();

  
  
}






