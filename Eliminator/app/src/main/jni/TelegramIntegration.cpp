// ════════════════════════════════════════════════════════════════
// TelegramIntegration.cpp — Chicken Dinner Screenshot → Telegram
// Bot: 8630757847:AAEN1gXVmuajeKhZdlAwn3s1ZelN3kcRtQY
// Sends to: 7359623655 and 5952524867
// Format: JPEG (screencap → /sdcard/DCIM/tg_win.png then convert)
// Quality: screencap native PNG → sent as-is (lossless, full res)
// ════════════════════════════════════════════════════════════════

#include <curl/curl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <string>
#include <android/log.h>
#include <atomic>

#define TGLOG(fmt, ...) __android_log_print(ANDROID_LOG_DEBUG, "TelegramBot", fmt, ##__VA_ARGS__)

// ── GL Screenshot bridge — both declared in main.cpp ────────────
// Telegram thread requests a capture, PostRender hook (GL thread)
// fulfils it with glReadPixels → BMP. Zero screencap, zero EGL hook.
extern std::atomic<bool> g_RequestGLShot;   // we set → true
extern std::atomic<bool> g_GLShotReady;     // GL thread sets → true when done
extern char          g_GLShotPath[512]; // GL thread writes the actual path

// ── Config ─────────────────────────────────────────────────────
static const char* TG_BOT_TOKEN   = "8913140631:";
static const char* TG_CHAT_IDS[] = { "1929210386", "5952524867", "7182189844", nullptr };
// Screenshot paths are now managed by the GL thread (main.cpp g_GLShotPath).
// Keeping these as unused fallbacks for reference only.
static const char* SCREENSHOT_PATH_KING     = "/data/data/com.bgmi/tg_win.bmp";
static const char* SCREENSHOT_PATH_KARTOOS  = "/data/data/com.bgmi/tg_win.bmp";
static const char* SCREENSHOT_PATH_FALLBACK = "/sdcard/Android/data/com.bgmi/files/tg_win.bmp";
static const char* SCREENSHOT_PATH_SDCARD   = "/sdcard/tg_win.bmp";
static const char* g_ActiveScreenshotPath   = SCREENSHOT_PATH_KING;

// ── Screenshot Quality / Format Info ───────────────────────────
// • screencap saves as PNG (lossless, no compression artifacts)
// • Full device screen resolution (e.g. 1920×1080 on most phones)
// • Telegram receives it as PNG photo — full quality, no re-encode
// • File size: ~1–4 MB depending on device resolution
// • Telegram auto-compresses photos >5MB, but PNG is usually under

// ── libcurl write callback (discard response) ──────────────────
static size_t CurlDevNull(void* ptr, size_t size, size_t nmemb, void* userdata) {
    (void)ptr; (void)userdata;
    return size * nmemb;
}

// ── Request a screenshot from the GL thread ────────────────────
// PostRender hook (GL thread) will call glReadPixels on next frame
// and write a BMP to g_GLShotPath, then set g_GLShotReady = true.
// We wait up to 4 seconds for it — one frame at 30 FPS = ~33 ms.
static bool CaptureScreenshot() {
    TGLOG("Requesting GL screenshot from render thread...");

    g_GLShotReady   = false;
    g_RequestGLShot = true;

    // Wait up to 4 seconds (40 × 100 ms) for the GL thread to fulfil
    for (int i = 0; i < 40 && !g_GLShotReady; i++) {
        usleep(100000); // 100 ms
    }

    if (!g_GLShotReady) {
        TGLOG("GL screenshot timed out — GL thread never responded");
        return false;
    }

    // Verify BMP exists and has real content (>54 bytes = past headers)
    FILE* f = fopen(g_GLShotPath, "rb");
    if (!f) { TGLOG("BMP file not found at %s", g_GLShotPath); return false; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fclose(f);

    // Update active path so SendPhoto reads the right file
    g_ActiveScreenshotPath = g_GLShotPath;

    TGLOG("GL screenshot OK — %s (%ld bytes)", g_GLShotPath, sz);
    return sz > 1000;
}

// ── Send screenshot to one chat ID ────────────────────────────
static bool SendPhotoToChat(const char* chatId, const char* caption) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        TGLOG("curl_easy_init failed");
        return false;
    }

    // Build URL: https://api.telegram.org/bot{TOKEN}/sendPhoto
    char url[512];
    snprintf(url, sizeof(url),
             "https://api.telegram.org/bot%s/sendPhoto", TG_BOT_TOKEN);

    // Build multipart form
    struct curl_httppost* post    = nullptr;
    struct curl_httppost* lastptr = nullptr;

    curl_formadd(&post, &lastptr,
                 CURLFORM_COPYNAME, "chat_id",
                 CURLFORM_COPYCONTENTS, chatId,
                 CURLFORM_END);

    curl_formadd(&post, &lastptr,
                 CURLFORM_COPYNAME, "caption",
                 CURLFORM_COPYCONTENTS, caption,
                 CURLFORM_END);

    curl_formadd(&post, &lastptr,
                 CURLFORM_COPYNAME, "photo",
                 CURLFORM_FILE, g_ActiveScreenshotPath,
                 CURLFORM_CONTENTTYPE, "image/bmp",
                 CURLFORM_END);

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_HTTPPOST, post);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlDevNull);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);

    CURLcode res = curl_easy_perform(curl);
    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);

    curl_formfree(post);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        TGLOG("curl error for chat %s: %s", chatId, curl_easy_strerror(res));
        return false;
    }
    TGLOG("Sent to chat %s — HTTP %ld", chatId, httpCode);
    return (httpCode == 200);
}

// ── Send text message (no photo) to one chat ID ───────────────
static bool SendTextToChat(const char* chatId, const char* text) {
    CURL* curl = curl_easy_init();
    if (!curl) return false;

    char url[512];
    snprintf(url, sizeof(url),
             "https://api.telegram.org/bot%s/sendMessage", TG_BOT_TOKEN);

    struct curl_httppost* post    = nullptr;
    struct curl_httppost* lastptr = nullptr;
    curl_formadd(&post, &lastptr,
                 CURLFORM_COPYNAME, "chat_id",
                 CURLFORM_COPYCONTENTS, chatId,
                 CURLFORM_END);
    curl_formadd(&post, &lastptr,
                 CURLFORM_COPYNAME, "text",
                 CURLFORM_COPYCONTENTS, text,
                 CURLFORM_END);

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_HTTPPOST, post);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlDevNull);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 8L);

    CURLcode res = curl_easy_perform(curl);
    curl_formfree(post);
    curl_easy_cleanup(curl);
    return (res == CURLE_OK);
}

// ── Background thread payload ──────────────────────────────────
struct TelegramPayload {
    char caption[512];
};

// Capture one screenshot and send it (with text fallback) to every chat.
static void CaptureAndSend(const char* caption) {
    bool shotOk = CaptureScreenshot();
    for (int i = 0; TG_CHAT_IDS[i] != nullptr; i++) {
        if (shotOk) {
            bool sent = SendPhotoToChat(TG_CHAT_IDS[i], caption);
            TGLOG("Photo to %s: %s", TG_CHAT_IDS[i], sent ? "OK" : "FAIL");
            if (!sent) SendTextToChat(TG_CHAT_IDS[i], caption);
        } else {
            char fallback[600];
            snprintf(fallback, sizeof(fallback),
                     "%s\n(Screenshot capture failed)", caption);
            SendTextToChat(TG_CHAT_IDS[i], fallback);
        }
    }
}

static void* TelegramUploadThread(void* arg) {
    TelegramPayload* payload = (TelegramPayload*)arg;

    TGLOG("Chicken upload thread started — 2 screenshots (instant + delayed)...");

    // ── Shot 1: right after chicken dinner (small delay so the WIN banner renders)
    sleep(1);
    CaptureAndSend(payload->caption);

    // ── Shot 2: ~3-4 seconds after chicken dinner
    sleep(3);
    CaptureAndSend(payload->caption);

    free(payload);
    TGLOG("Upload thread done");
    return nullptr;
}

// ── Public API: call this on Chicken Dinner ────────────────────
void OnChickenDinnerDetected() {
    TGLOG("Chicken Dinner detected! Spawning upload thread...");

    TelegramPayload* payload = (TelegramPayload*)malloc(sizeof(TelegramPayload));
    if (!payload) return;

    snprintf(payload->caption, sizeof(payload->caption),
             "🏆 CHICKEN DINNER! 🏆\n"
             "🎮 ZYROX BYPASS\n"
             "📸 Auto-screenshot");

    pthread_t tid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&tid, &attr, TelegramUploadThread, payload);
    pthread_attr_destroy(&attr);
}
