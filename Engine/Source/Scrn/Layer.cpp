#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <future>
#include <new>
#include <vector>
#include "Engine/Source/Event/Event.h"
#include "Engine/Source/Event/EvtPerf.h" // HD: hdCataRenderPerf
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Gxu/Gxu.h"
#include "Engine/Source/Gxu/GxuFont.h"
#include "Engine/Source/Images/ImageWriter.h"
#include "Engine/Source/Images/tga.h"
#include "Engine/Source/Base/Handle.h"
#include "Engine/Source/Os/OsClipboard.h"
#include "Engine/Source/Os/OsFile.h"
#include "Engine/Source/Os/System.h"
#include "Engine/Source/Os/Time.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/Scrn/Layer.h"
#include "Engine/Source/Scrn/Scrn.h"
#include "Engine/Source/SoundEngine/SoundEngine.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/Tempest/C44Matrix.h"

// STATIC: 0x009EDCB8
static const RECTF s_defaultRect = { 0.0f, 0.0f, 1.0f, 1.0f };

// STATIC: 0x00AC1B88
static char s_screenshotFormat[16] = "jpeg";

// STATIC: 0x00AC1B98
static uint32_t s_screenshotQuality = 60;

// STATIC: 0x00AC1B9C
static TSExplicitList<CILayer, offsetof(CILayer, m_zorderlink)> s_zorderlist;

// STATIC: 0x00B49A10
static float s_elapsedSec;

// STATIC: 0x00B49A18
static int32_t s_noPresent;

struct ScreenshotRequest {
    void (*callback)(int32_t);
    uint8_t stamp[128]; // ImageWriter's maximum. GetClientStamp reuses its buffer.
    uint32_t size;
    bool copyToClipboard;
};

struct ScreenshotJpeg {
    ScreenshotRequest request;
    char fileName[260];
    uint32_t width, height, quality;
    bool embed;
    std::vector<CImVector> pixels;
};

// One frame per paint, with a bound on the number of full-resolution copies.
static constexpr size_t kMaxScreenshots = 4;
static std::deque<ScreenshotRequest> s_requests;
static std::deque<ScreenshotJpeg> s_jpegs;
static std::future<int32_t> s_write;

static int32_t WriteScreenshotJpeg(ScreenshotJpeg& shot) {
    // Only the worker touches ImageWriter's global encoder. Use its default
    // malloc/free pair so the worker needs no game or graphics context.
    if (!ImageWriterInitialize(shot.request.size, nullptr, nullptr, 0)) {
        return 0;
    }

    if (shot.embed) {
        ImageWriterEmbedData(shot.pixels.data(), shot.width, shot.height, 4, shot.request.stamp, shot.request.size);
    }
    int32_t success = ImageWriterWriteJpeg(shot.fileName, shot.pixels.data(), shot.width, shot.height, 4, shot.quality);
    ImageWriterShutdown();
    return success;
}

static void StartScreenshotWrite() {
    // Appending to a deque keeps the active frame's address stable until get().
    try {
        s_write = std::async(std::launch::async, WriteScreenshotJpeg, std::ref(s_jpegs.front()));
    } catch (const std::system_error&) {
        // If the worker cannot start, keep the shot and save it on the next idle.
        s_write = std::async(std::launch::deferred, WriteScreenshotJpeg, std::ref(s_jpegs.front()));
    }
}

// VERIFY: cbcfc981 auto
// OFFSET: 0x004A8460
static int32_t OnIdle(const void* data, void* param) {
    OsClipboardRetryImage();
    s_elapsedSec += static_cast<const EVENT_DATA_IDLE*>(data)->m_elapsedSec;

    if (s_write.valid() && s_write.wait_for(std::chrono::seconds(0)) != std::future_status::timeout) {
        int32_t success = s_write.get();
        auto callback = s_jpegs.front().request.callback;
        s_jpegs.pop_front();
        if (!s_jpegs.empty()) {
            StartScreenshotWrite();
        }
        callback(success); // Lua events stay on the main thread.
    }

    return 1;
}

// VERIFY: f03a908c auto
// OFFSET: 0x004A8480
void ScrnSetScreenshotFormat(const char* format) {
    SStrCopy(s_screenshotFormat, format, sizeof(s_screenshotFormat));
}

// VERIFY: 228fd240 manual
// OFFSET: 0x004A84A0
void ScrnSetScreenshotQuality(uint32_t quality) {
    if (quality > 10) {
        quality = 10;
    } else if (quality < 1) {
        quality = 1;
    }

    s_screenshotQuality = static_cast<uint32_t>(quality * 5.5f + 45.0f);
}

// VERIFY: 8f3185ff auto
// OFFSET: 0x004A8500
void ScrnLayerSetRect(HLAYER layer, const RECTF* rect) {
    reinterpret_cast<CILayer*>(layer)->m_rect = *rect;
}

// VERIFY: e30052be auto
// OFFSET: 0x004A8530
uint32_t ScrnLayerGetFlags(HLAYER layer) {
    return reinterpret_cast<CILayer*>(layer)->m_flags;
}

// VERIFY: 4573bf37 auto
// OFFSET: 0x004A8540
void ScrnLayerSetFlags(HLAYER layer, uint32_t flags) {
    reinterpret_cast<CILayer*>(layer)->m_flags = flags;
}

// VERIFY: 2c71a8fb auto
// OFFSET: 0x004A8550
void ScrnScreenshot(void (*callback)(int32_t success), uint8_t* data, uint32_t size) {
    if (!callback) {
        return;
    }
    ScreenshotRequest request{};
    if (size > sizeof(request.stamp) || (size && !data) || s_requests.size() + s_jpegs.size() >= kMaxScreenshots) {
        callback(0);
        return;
    }
    request.callback = callback;
    request.copyToClipboard = EventIsDispatchingKey(KEY_PRINTSCREEN);
    request.size = size;
    if (size) {
        std::memcpy(request.stamp, data, size);
    }
    s_requests.push_back(request);
}

// OFFSET: 0x004A8570
static void CaptureScreen(ScreenshotRequest const& request) {
    uint32_t width, height;
    const CImVector* pixels;
    g_theGxDevicePtr->DeviceReadScreenShot(width, height, pixels);
    if (!pixels || !width || !height) {
        request.callback(0);
        return;
    }

    // Copy the raw frame before the JPEG worker embeds data or the device
    // releases it. Clipboard availability never determines file-save success.
    if (request.copyToClipboard) {
        OsClipboardPutImage(g_theGxDevicePtr->DeviceWindow(), pixels, width, height);
    }

    OsCreateDirectory("Screenshots", 0);
    char timeStamp[260];
    OsGetTimeStamp(timeStamp, sizeof(timeStamp));

    // Assign names at capture time, including distinct names for rapid shots.
    static char s_lastStamp[260];
    static uint32_t s_sameStamp;
    if (SStrCmp(s_lastStamp, timeStamp, STORM_MAX_STR)) {
        SStrCopy(s_lastStamp, timeStamp, sizeof(s_lastStamp));
        s_sameStamp = 0;
    } else {
        SStrPrintf(timeStamp, sizeof(timeStamp), "%s_%02u", s_lastStamp, ++s_sameStamp + 1);
    }

    if (!SStrCmpI(s_screenshotFormat, "tga", STORM_MAX_STR)) {
        char fileName[260];
        SStrPrintf(fileName, sizeof(fileName), "%s\\WoWScrnShot_%s.tga", "Screenshots", timeStamp);
        CTgaFile tga;
        int32_t success = tga.SetImage(pixels, width, height, 32, 8, 1, 0) && tga.RemoveAlphaChannels()
            && tga.Compress() && tga.Write(fileName);
        tga.Close();
        request.callback(success);
        return;
    }

    ScreenshotJpeg& shot = s_jpegs.emplace_back();
    shot.request = request;
    SStrPrintf(shot.fileName, sizeof(shot.fileName), "%s\\WoWScrnShot_%s.jpg", "Screenshots", timeStamp);
    shot.width = width;
    shot.height = height;
    shot.quality = s_screenshotQuality;
    shot.embed = SStrCmpI(s_screenshotFormat, "png", STORM_MAX_STR) && shot.quality < 100;
    try {
        shot.pixels.assign(pixels, pixels + static_cast<size_t>(width) * height);
    } catch (const std::bad_alloc&) {
        s_jpegs.pop_back();
        request.callback(0);
        return;
    }
    if (!s_write.valid()) {
        StartScreenshotWrite();
    }
}

// VERIFY: 52c6418c manual
// OFFSET: 0x004A8720
static int32_t OnPaint(const void* data, void* param) {
    if (GxHasContext() && GxIsWindowVisible()) {
        HSRGN rgn;
        SRgnCreate(&rgn, 0);

        RECTF screen = { 0.0f, 0.0f, 1.0f, 1.0f };
        SRgnCombineRectf(rgn, &screen, nullptr, 2);

        for (CILayer* layer = s_zorderlist.Tail(); layer; layer = s_zorderlist.Prev(layer)) {
            SRgnGetBoundingRectf(rgn, &layer->m_visible);

            layer->m_visible.left = layer->m_rect.left >= layer->m_visible.left ? layer->m_rect.left : layer->m_visible.left;
            layer->m_visible.bottom = layer->m_rect.bottom >= layer->m_visible.bottom ? layer->m_rect.bottom : layer->m_visible.bottom;
            layer->m_visible.right = layer->m_rect.right <= layer->m_visible.right ? layer->m_rect.right : layer->m_visible.right;
            layer->m_visible.top = layer->m_rect.top <= layer->m_visible.top ? layer->m_rect.top : layer->m_visible.top;

            if (!(layer->m_flags & 1)) {
                SRgnCombineRectf(rgn, &layer->m_rect, nullptr, 4);
            }
        }

        SRgnDelete(rgn);

        float minX;
        float maxX;
        float minY;
        float maxY;
        float minZ;
        float maxZ;
        GxXformViewport(minX, maxX, minY, maxY, minZ, maxZ);

        CILayer* next;

        for (CILayer* layer = s_zorderlist.Head(); !s_zorderlist.IsEnd(layer); layer = next) {
            next = s_zorderlist.RawNext(layer);

            if (layer->m_visible.left < layer->m_visible.right && layer->m_visible.bottom < layer->m_visible.top) {
                if (layer->m_flags & 4) {
                    GxXformSetViewport(0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f);
                } else {
                    GxXformSetViewport(layer->m_visible.left, layer->m_visible.right, layer->m_visible.bottom, layer->m_visible.top, 0.0f, 1.0f);
                }

                if (layer->m_flags & 2) {
                    C44Matrix view;
                    C44Matrix proj;
                    GxuXformCreateOrtho(layer->m_visible.left, layer->m_visible.right, layer->m_visible.bottom, layer->m_visible.top, 0.0f, 500.0f, proj);
                    GxXformSetView(view);
                    GxXformSetProjection(proj);
                }

                layer->m_paintFunc(layer->m_param, &layer->m_rect, &layer->m_visible, s_elapsedSec);
            }
        }

        GxXformSetViewport(minX, maxX, minY, maxY, minZ, maxZ);
        GxuFontUpdate();

        if (!s_noPresent) {
            if (!s_requests.empty()) {
                ScreenshotRequest request = s_requests.front();
                s_requests.pop_front();
                g_theGxDevicePtr->DeviceTakeScreenShot();
                GxScenePresent();
                CaptureScreen(request);
                g_theGxDevicePtr->DeviceClearScreenShot();
                s_elapsedSec = 0.0f;

                return 1;
            }

            uint64_t hdPerf = EvtPerfBegin(); // HD: hdCataRenderPerf
            GxScenePresent();
            EvtPerfEnd(EVTPERF_PRESENT, hdPerf);
        }

        s_elapsedSec = 0.0f;
    } else {
        GxScenePresent();

        if (OsSleepInBackground()) {
            uint32_t count = OsGetBackgroundSleepMs() / 25;

            for (uint32_t i = 0; i < count; i++) {
                OsSleep(25);
                SE2::HeartBeat(nullptr, nullptr);
            }

            uint32_t remainder = OsGetBackgroundSleepMs() - count * 25;

            if (remainder) {
                OsSleep(remainder);
            }
        }
    }

    return 1;
}

// VERIFY: 04c6e74c auto
// OFFSET: 0x004A8B80
void ILayerInitialize() {
    EventRegister(EVENT_ID_IDLE, OnIdle);
    EventRegister(EVENT_ID_PAINT, OnPaint);
}

// VERIFY: 7c08fb34 auto
// OFFSET: 0x004A8BA0
static void ILayerPaint() {
    OnPaint(nullptr, nullptr);
}

// VERIFY: 38fdd351 manual
// OFFSET: 0x004A8BB0
void ScrnLayerCreate(const RECTF* rect, float zorder, uint32_t flags, void* param, void (*paintFunc)(void* param, const RECTF* rect, const RECTF* visible, float elapsedSec), HLAYER* layer) {
    const RECTF* layerRect = rect ? rect : &s_defaultRect;

    void* mem = SMemAlloc(sizeof(CILayer), "HLAYER", SLOG_OBJECT, 0);
    CILayer* ilayer = mem ? new (mem) CILayer : nullptr;

    ilayer->m_rect = *layerRect;
    ilayer->m_zorder = zorder;
    ilayer->m_flags = flags;
    ilayer->m_param = param;
    ilayer->m_paintFunc = paintFunc;

    CILayer* existing;

    for (existing = s_zorderlist.Tail(); existing && zorder < existing->m_zorder; existing = s_zorderlist.Prev(existing)) {
    }

    s_zorderlist.LinkNode(ilayer, 1, existing);

    *layer = reinterpret_cast<HLAYER>(HandleCreate(ilayer, "HLAYER"));
}

// VERIFY: fc689bb0 manual
// OFFSET: 0x004A8C90
CILayer::~CILayer() {
}

// VERIFY: 393d0327 auto
// OFFSET: 0x004A8B60
void ILayerDestroy() {
    EventUnregister(EVENT_ID_IDLE, OnIdle);
    EventUnregister(EVENT_ID_PAINT, OnPaint);
    // Finish captured frames before teardown without calling a destroyed UI.
    OsClipboardCancelImage();
    s_requests.clear();
    if (s_write.valid()) {
        s_write.get();
        s_jpegs.pop_front();
    }
    for (ScreenshotJpeg& shot : s_jpegs) {
        WriteScreenshotJpeg(shot);
    }
    s_jpegs.clear();
}

// VERIFY: 867daeb1 auto
// OFFSET: 0x004A8D00
void ScrnLayerPaint() {
    ILayerPaint();
}
