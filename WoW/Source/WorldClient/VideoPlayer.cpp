#include "WoW/Source/WorldClient/VideoPlayer.h"

#include <windows.h>
#include <objbase.h>
#include <shlwapi.h>
#include <d3d11.h>
#include <dxgi.h>
#include <DispatcherQueue.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Composition.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include "ThirdParty/WebView2/include/WebView2.h"

// ---------------------------------------------------------------- Windows 7 and Wine
// The client must start where there is no Windows Runtime, so nothing here may be an import of the exe: the calls that
// Windows 7 does not have are looked up when they are first made. C++/WinRT lets a program bring its own.
namespace {
template <class F>
F Find(const wchar_t* library, const char* name) {
    const HMODULE module = LoadLibraryExW(library, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return module ? reinterpret_cast<F>(GetProcAddress(module, name)) : nullptr;
}
}

extern "C" {
int32_t __stdcall WINRT_IMPL_RoGetActivationFactory(void* name, winrt::guid const& iid, void** factory) noexcept {
    static const auto call = Find<int32_t(__stdcall*)(void*, winrt::guid const&, void**)>(L"combase.dll", "RoGetActivationFactory");
    return call ? call(name, iid, factory) : E_NOTIMPL;
}
int32_t __stdcall WINRT_IMPL_RoGetAgileReference(uint32_t options, winrt::guid const& iid, void* object, void** reference) noexcept {
    static const auto call = Find<int32_t(__stdcall*)(uint32_t, winrt::guid const&, void*, void**)>(L"combase.dll", "RoGetAgileReference");
    return call ? call(options, iid, object, reference) : E_NOTIMPL;
}
int32_t __stdcall WINRT_IMPL_RoOriginateLanguageException(int32_t error, void* message, void* exception) noexcept {
    static const auto call = Find<int32_t(__stdcall*)(int32_t, void*, void*)>(L"combase.dll", "RoOriginateLanguageException");
    return call ? call(error, message, exception) : 0;
}
int32_t __stdcall WINRT_IMPL_RoCaptureErrorContext(int32_t) noexcept {
    return 0;
}
void __stdcall WINRT_IMPL_RoFailFastWithErrorContext(int32_t) noexcept {
    abort();
}
int32_t __stdcall WINRT_IMPL_RoTransformError(int32_t, int32_t, void*) noexcept {
    return 0;
}
}

// The WebView2 loader imports EventSetInformation, which Windows 7 has only with an update, to name its diagnostics.
// Defining the import here keeps it out of the exe.
static unsigned long __stdcall NoEventInformation(unsigned long long, int, void*, unsigned long) noexcept {
    return ERROR_NOT_SUPPORTED;
}
extern "C" void* __imp_EventSetInformation = reinterpret_cast<void*>(&NoEventInformation);

namespace VideoPlayer {
namespace {
using winrt::com_ptr;
namespace Capture = winrt::Windows::Graphics::Capture;
namespace DirectX = winrt::Windows::Graphics::DirectX;
namespace Composition = winrt::Windows::UI::Composition;

// The page is never on the internet: the browser asks for this address and gets PAGE from us. It is our own site's name
// because YouTube wants to be told truthfully who shows its player (error 153 without it).
constexpr wchar_t ADDRESS[] = L"https://centurionpvp.com/arena-screen";
constexpr wchar_t SITE[] = L"https://centurionpvp.com/";
constexpr uint32_t TICK = 15;               // ms between two looks for a new picture
constexpr uint32_t ASK_TIMEOUT = 15000;

// To the page:    PLAY|id|seconds   STOP   VOLUME|percent   ASK|id
// From the page:  READY   STATE|id|state|at|length   ERROR|id|code   ANSWER|id|code|live|length|title
const char PAGE[] = R"page(<!doctype html><html><head><meta charset="utf-8"><title>Centurion arena screen</title>
<style>html,body{margin:0;height:100%;background:#000;overflow:hidden}
#show,#ask{position:absolute;left:0;top:0;width:100%;height:112.5%;transform-origin:0 0;transform:scaleY(calc(8/9))}#ask{z-index:0}#show{z-index:1}iframe{border:0}
#black{position:absolute;left:0;top:0;width:100%;height:100%;z-index:2;background:#000}</style></head><body>
<div id="ask"><div id="askPlayer"></div></div><div id="show"><div id="showPlayer"></div></div><div id="black"></div>
<script>
'use strict';
const say = text => chrome.webview.postMessage(text);
const black = document.getElementById('black');
let show = null, showReady = false, want = null, volume = 50, corrected = 0;
let ask = null, askReady = false, question = null, askedAt = 0;
const vars = more => Object.assign({autoplay: 1, controls: 0, disablekb: 1, fs: 0, playsinline: 1, rel: 0,
    iv_load_policy: 3, origin: location.origin}, more);
const place = () => Math.max(0, (performance.now() - want.zero) / 1000);

function begin() {
    corrected = performance.now();
    if (!show) {
        show = new YT.Player('showPlayer', {width: '100%', height: '100%', host: 'https://www.youtube-nocookie.com',
            videoId: want.id, playerVars: vars({start: Math.floor(place())}), events: {
                onReady: () => { showReady = true; show.unMute(); show.setVolume(volume); if (want) load(); else show.stopVideo(); },
                onStateChange: tell,
                onError: e => { if (want) say('ERROR|' + want.id + '|' + e.data); }}});
    } else if (showReady) {
        load();
    }
}
function load() {
    corrected = performance.now();
    show.loadVideoById({videoId: want.id, startSeconds: place()});
}
function tell() {
    if (!want || !showReady) return;
    const data = show.getVideoData ? show.getVideoData() : null;
    if (!data || data.video_id !== want.id) return;
    const state = show.getPlayerState(), at = show.getCurrentTime() || 0, length = show.getDuration() || 0;
    if (state === 1) {
        black.style.display = 'none';
        const now = performance.now(), should = place();
        // Everybody sees the same second: after a slow start, an ad or a hiccup, go where the others are.
        if (Math.abs(should - at) > 1.5 && now - corrected > 4000 && (!length || should < length - 1)) {
            corrected = now;
            show.seekTo(should, true);
        }
    } else if (state === 2) {
        show.playVideo();
    }
    say('STATE|' + want.id + '|' + state + '|' + at.toFixed(2) + '|' + length.toFixed(2));
}
function answer(code) {
    const q = question;
    question = null;
    if (!q) return;
    const data = askReady && ask.getVideoData ? ask.getVideoData() || {} : {};
    const length = code ? 0 : ask.getDuration() || 0;
    if (askReady) ask.stopVideo();
    say('ANSWER|' + q + '|' + code + '|' + (data.isLive ? 1 : 0) + '|' + length.toFixed(2) + '|' + (code ? '' : data.title || ''));
}
function look() {
    if (!question) return;
    if (performance.now() - askedAt > 14000) return answer(-1);
    if (!askReady || !ask.getVideoData) return;
    const data = ask.getVideoData();
    if (!data || data.video_id !== question) return;
    const state = ask.getPlayerState();
    if ((state === 1 && (ask.getDuration() > 0 || data.isLive)) || (state === 5 && ask.getDuration() > 0)) answer(0);
}
function inquire(id) {
    question = id;
    askedAt = performance.now();
    if (!ask) {
        ask = new YT.Player('askPlayer', {width: '100%', height: '100%', host: 'https://www.youtube-nocookie.com',
            videoId: id, playerVars: vars({mute: 1}), events: {
                onReady: () => { askReady = true; ask.mute(); if (question && question !== id) ask.loadVideoById(question); },
                onStateChange: look, onError: e => answer(e.data)}});
    } else if (askReady) {
        ask.mute();
        ask.loadVideoById(id);
    }
}
chrome.webview.addEventListener('message', e => {
    const p = e.data.split('|');
    if (p[0] === 'PLAY') {
        const other = !want || want.id !== p[1];
        want = {id: p[1], zero: performance.now() - Number(p[2]) * 1000};
        if (other) { black.style.display = 'block'; begin(); }
    } else if (p[0] === 'STOP') {
        want = null;
        black.style.display = 'block';
        if (showReady) show.stopVideo();
    } else if (p[0] === 'VOLUME') {
        volume = Number(p[1]);
        if (showReady) { show.unMute(); show.setVolume(volume); }
    } else if (p[0] === 'ASK') {
        inquire(p[1]);
    }
});
window.onYouTubeIframeAPIReady = () => { say('READY'); setInterval(tell, 250); setInterval(look, 100); };
const api = document.createElement('script');
api.src = 'https://www.youtube.com/iframe_api';
api.onerror = () => say('OFFLINE');
document.head.appendChild(api);
</script></body></html>)page";

// ---------------------------------------------------------------- between the two threads

std::thread& s_thread = *new std::thread;   // never destroyed: the process may end while it runs
HANDLE s_wake;                      // a note was left
std::atomic<bool> s_quit;
std::mutex& s_lock = *new std::mutex;   // all below
Status s_status;
Answer s_answer;
bool s_hasAnswer;
std::string s_play;                 // the video wanted, empty = none
double s_playZero;                  // Seconds() at which it was at its beginning
bool s_playNew;
bool s_playAgain;                   // from scratch, though it may be the video that is on
std::string s_ask;
bool s_askNew;
double s_askedAt;
int32_t s_volume = 50;
bool s_volumeNew;
std::vector<uint32_t> s_picture;
bool s_pictureNew;

double Seconds() {
    return GetTickCount64() / 1000.0;
}

std::wstring Wide(const std::string& text) {
    std::wstring out(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), static_cast<int>(out.size()));
    return out;
}

std::string Narrow(const wchar_t* text) {
    const int length = static_cast<int>(wcslen(text));
    std::string out(WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
    return out;
}

std::vector<std::string> Split(const std::string& text, size_t most) {
    std::vector<std::string> parts;
    size_t from = 0;
    while (parts.size() + 1 < most) {
        const size_t to = text.find('|', from);
        if (to == std::string::npos) {
            break;
        }
        parts.push_back(text.substr(from, to - from));
        from = to + 1;
    }
    parts.push_back(text.substr(from));
    return parts;
}

// ---------------------------------------------------------------- COM

// One handler for whatever WebView2 calls back.
template <class Interface, class... Args>
struct Handler : winrt::implements<Handler<Interface, Args...>, Interface> {
    std::function<HRESULT(Args...)> call;
    explicit Handler(std::function<HRESULT(Args...)> f) : call(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE Invoke(Args... args) override { return call(args...); }
};

using EnvironmentDone = Handler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>;
using ControllerDone = Handler<ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler, HRESULT, ICoreWebView2CompositionController*>;
using ResourceAsked = Handler<ICoreWebView2WebResourceRequestedEventHandler, ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs*>;
using MessageCame = Handler<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>;
using Navigating = Handler<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>;
using WindowAsked = Handler<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>;
using PermissionAsked = Handler<ICoreWebView2PermissionRequestedEventHandler, ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs*>;
using ProcessFailed = Handler<ICoreWebView2ProcessFailedEventHandler, ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*>;

// The browser is started with two switches; everything else is as Edge wants it.
struct Options : winrt::implements<Options, ICoreWebView2EnvironmentOptions> {
    static HRESULT Copy(const wchar_t* text, LPWSTR* value) {
        return value ? SHStrDupW(text, value) : E_POINTER;
    }
    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR* value) override {
        // Sound without a click first; and the window is never on the screen, which is no reason to stop drawing.
        return Copy(L"--autoplay-policy=no-user-gesture-required --disable-features=CalculateNativeWinOcclusion", value);
    }
    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_Language(LPWSTR* value) override { return Copy(L"", value); }
    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR* value) override { return Copy(L"109.0.1518.46", value); }
    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL* value) override { *value = FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL) override { return E_NOTIMPL; }
};

// ---------------------------------------------------------------- the browser's thread

struct Browser : std::enable_shared_from_this<Browser> {
    HWND window = nullptr;
    winrt::Windows::System::DispatcherQueueController queue{ nullptr };
    Composition::Compositor compositor{ nullptr };
    Composition::ContainerVisual root{ nullptr };
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> context;
    com_ptr<ID3D11Texture2D> staging;
    std::vector<uint32_t> making;
    DirectX::Direct3D11::IDirect3DDevice captureDevice{ nullptr };
    Capture::Direct3D11CaptureFramePool pool{ nullptr };
    Capture::GraphicsCaptureSession session{ nullptr };
    com_ptr<ICoreWebView2Environment> environment;
    com_ptr<ICoreWebView2Controller> controller;
    com_ptr<ICoreWebView2CompositionController> composition;
    com_ptr<ICoreWebView2> view;
    bool pageReady = false;
    bool dead = false;
    bool ended = false;

    void Fail() {
        dead = true;
    }

    // A callback may still come when we are done with the browser.
    template <class F>
    auto Guard(F f) {
        return [weak = weak_from_this(), f](auto... args) -> HRESULT {
            const auto alive = weak.lock();
            return alive && !alive->ended ? f(args...) : S_OK;
        };
    }

    void Send(const std::string& text) {
        if (view) {
            view->PostWebMessageAsString(Wide(text).c_str());
        }
    }

    void OnMessage(const std::string& text) {
        const std::vector<std::string> kind = Split(text, 2);
        std::lock_guard<std::mutex> lock(s_lock);
        if (kind[0] == "READY") {
            pageReady = true;
            s_playNew = !s_play.empty();
            s_askNew = !s_ask.empty();
            s_volumeNew = true;
            if (s_status.state == State::Starting) {
                s_status.state = s_play.empty() ? State::Idle : State::Loading;
            }
            SetEvent(s_wake);
        } else if (kind[0] == "OFFLINE") {
            dead = true;
        } else if (kind[0] == "STATE") {
            const std::vector<std::string> p = Split(text, 5);
            if (p.size() != 5 || p[1] != s_play || s_status.state == State::Failed) {
                return;
            }
            const int state = atoi(p[2].c_str());
            s_status.id = p[1];
            s_status.at = atof(p[3].c_str());
            s_status.length = atof(p[4].c_str());
            s_status.state = state == 1 ? State::Playing : state == 0 ? State::Ended : State::Loading;
        } else if (kind[0] == "ERROR") {
            const std::vector<std::string> p = Split(text, 3);
            if (p.size() == 3 && p[1] == s_play) {
                s_status.id = p[1];
                s_status.state = State::Failed;
                s_status.error = atoi(p[2].c_str());
            }
        } else if (kind[0] == "ANSWER") {
            const std::vector<std::string> p = Split(text, 6);
            if (p.size() == 6 && p[1] == s_ask) {
                s_answer = {};
                s_answer.id = p[1];
                s_answer.error = atoi(p[2].c_str());
                s_answer.good = !s_answer.error;
                s_answer.live = p[3] == "1";
                s_answer.length = atof(p[4].c_str());
                s_answer.title = p[5];
                s_hasAnswer = true;
                s_ask.clear();
            }
        }
    }

    void SetUpPage() {
        com_ptr<ICoreWebView2Settings> settings;
        winrt::check_hresult(view->get_Settings(settings.put()));
        settings->put_AreDevToolsEnabled(FALSE);
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_AreDefaultScriptDialogsEnabled(FALSE);
        settings->put_AreHostObjectsAllowed(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_IsZoomControlEnabled(FALSE);

        EventRegistrationToken token;
        winrt::check_hresult(view->AddWebResourceRequestedFilter(ADDRESS, COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL));
        view->add_WebResourceRequested(winrt::make<ResourceAsked>(Guard([this](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) {
            com_ptr<IStream> stream;
            stream.attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(PAGE), sizeof(PAGE) - 1));
            com_ptr<ICoreWebView2WebResourceResponse> response;
            environment->CreateWebResourceResponse(stream.get(), 200, L"OK",
                L"Content-Type: text/html; charset=utf-8\r\nReferrer-Policy: strict-origin-when-cross-origin", response.put());
            return args->put_Response(response.get());
        })).get(), &token);
        view->add_WebMessageReceived(winrt::make<MessageCame>(Guard([this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
            LPWSTR source = nullptr;
            LPWSTR text = nullptr;
            // Only our own page is listened to, not YouTube's.
            if (SUCCEEDED(args->get_Source(&source)) && !wcsncmp(source, SITE, wcslen(SITE)) && SUCCEEDED(args->TryGetWebMessageAsString(&text))) {
                OnMessage(Narrow(text));
            }
            CoTaskMemFree(source);
            CoTaskMemFree(text);
            return S_OK;
        })).get(), &token);
        view->add_NavigationStarting(winrt::make<Navigating>([](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) {
            LPWSTR to = nullptr;
            if (FAILED(args->get_Uri(&to)) || wcscmp(to, ADDRESS)) {
                args->put_Cancel(TRUE);
            }
            CoTaskMemFree(to);
            return S_OK;
        }).get(), &token);
        view->add_NewWindowRequested(winrt::make<WindowAsked>([](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) {
            return args->put_Handled(TRUE);
        }).get(), &token);
        view->add_PermissionRequested(winrt::make<PermissionAsked>([](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) {
            return args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
        }).get(), &token);
        view->add_ProcessFailed(winrt::make<ProcessFailed>(Guard([this](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) {
            COREWEBVIEW2_PROCESS_FAILED_KIND kind;
            if (SUCCEEDED(args->get_ProcessFailedKind(&kind)) && (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED ||
                kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED)) {
                Fail();
            }
            return S_OK;
        })).get(), &token);
        winrt::check_hresult(view->Navigate(ADDRESS));
    }

    void StartCapture() {
        const auto create = Find<decltype(&D3D11CreateDevice)>(L"d3d11.dll", "D3D11CreateDevice");
        const auto wrap = Find<HRESULT(WINAPI*)(IDXGIDevice*, IInspectable**)>(L"d3d11.dll", "CreateDirect3D11DeviceFromDXGIDevice");
        if (!create || !wrap) {
            winrt::throw_hresult(E_NOTIMPL);
        }
        winrt::check_hresult(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
            D3D11_SDK_VERSION, device.put(), nullptr, context.put()));
        winrt::Windows::Foundation::IInspectable wrapped{ nullptr };
        winrt::check_hresult(wrap(device.as<IDXGIDevice>().get(), reinterpret_cast<IInspectable**>(winrt::put_abi(wrapped))));
        captureDevice = wrapped.as<DirectX::Direct3D11::IDirect3DDevice>();

        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = WIDTH;
        desc.Height = HEIGHT;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        winrt::check_hresult(device->CreateTexture2D(&desc, nullptr, staging.put()));

        const auto item = Capture::GraphicsCaptureItem::CreateFromVisual(root);
        pool = Capture::Direct3D11CaptureFramePool::CreateFreeThreaded(captureDevice,
            DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, { static_cast<int32_t>(WIDTH), static_cast<int32_t>(HEIGHT) });
        session = pool.CreateCaptureSession(item);
        session.StartCapture();
    }

    void Start() {
        winrt::check_bool(Capture::GraphicsCaptureSession::IsSupported());
        const auto createQueue = Find<decltype(&CreateDispatcherQueueController)>(L"CoreMessaging.dll", "CreateDispatcherQueueController");
        if (!createQueue) {
            winrt::throw_hresult(E_NOTIMPL);
        }
        const DispatcherQueueOptions options = { sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE };
        winrt::check_hresult(createQueue(options, reinterpret_cast<ABI::Windows::System::IDispatcherQueueController**>(winrt::put_abi(queue))));

        WNDCLASSW kind = {};
        kind.lpfnWndProc = DefWindowProcW;
        kind.hInstance = GetModuleHandleW(nullptr);
        kind.lpszClassName = L"CenturionArenaScreen";
        RegisterClassW(&kind);
        window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kind.lpszClassName, L"", WS_POPUP, 0, 0, WIDTH, HEIGHT, nullptr, nullptr, kind.hInstance, nullptr);
        winrt::check_bool(window != nullptr);

        compositor = Composition::Compositor();
        root = compositor.CreateContainerVisual();
        root.Size({ static_cast<float>(WIDTH), static_cast<float>(HEIGHT) });

#ifdef WOWDECOMP_ARCH_32
        winrt::throw_hresult(E_NOTIMPL);    // the loader is only here for x64
#else
        // What the browser keeps goes in the client's own cache folder.
        wchar_t folder[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, folder, MAX_PATH);
        PathRemoveFileSpecW(folder);
        const std::wstring data = std::wstring(folder) + L"\\Cache\\ArenaScreen";
        const auto browserOptions = winrt::make<Options>();
        winrt::check_hresult(CreateCoreWebView2EnvironmentWithOptions(nullptr, data.c_str(), browserOptions.get(),
            winrt::make<EnvironmentDone>(Guard([this](HRESULT result, ICoreWebView2Environment* made) { return OnEnvironment(result, made); })).get()));
#endif
    }

    HRESULT OnEnvironment(HRESULT result, ICoreWebView2Environment* made) {
        if (FAILED(result) || !made || s_quit) {
            Fail();
            return S_OK;
        }
        environment.copy_from(made);
        const auto done = winrt::make<ControllerDone>(Guard([this](HRESULT result, ICoreWebView2CompositionController* made) { return OnController(result, made); }));
        // Nothing of what is watched stays on the disk, where the runtime can do that.
        const auto newer = environment.try_as<ICoreWebView2Environment10>();
        com_ptr<ICoreWebView2ControllerOptions> options;
        if (newer && SUCCEEDED(newer->CreateCoreWebView2ControllerOptions(options.put()))) {
            options->put_IsInPrivateModeEnabled(TRUE);
            if (SUCCEEDED(newer->CreateCoreWebView2CompositionControllerWithOptions(window, options.get(), done.get()))) {
                return S_OK;
            }
        }
        const auto old = environment.try_as<ICoreWebView2Environment3>();
        if (!old || FAILED(old->CreateCoreWebView2CompositionController(window, done.get()))) {
            Fail();
        }
        return S_OK;
    }

    HRESULT OnController(HRESULT result, ICoreWebView2CompositionController* made) {
        if (FAILED(result) || !made) {
            Fail();
            return S_OK;
        }
        try {
            composition.copy_from(made);
            controller = composition.as<ICoreWebView2Controller>();
            winrt::check_hresult(composition->put_RootVisualTarget(reinterpret_cast<IUnknown*>(winrt::get_abi(root))));
            // One pixel of the page is one of the picture, whatever the monitor is set to.
            if (const auto scaled = controller.try_as<ICoreWebView2Controller3>()) {
                scaled->put_ShouldDetectMonitorScaleChanges(FALSE);
                scaled->put_RasterizationScale(1.0);
                scaled->put_BoundsMode(COREWEBVIEW2_BOUNDS_MODE_USE_RAW_PIXELS);
            }
            winrt::check_hresult(controller->put_Bounds({ 0, 0, static_cast<LONG>(WIDTH), static_cast<LONG>(HEIGHT) }));
            winrt::check_hresult(controller->put_IsVisible(TRUE));
            winrt::check_hresult(controller->get_CoreWebView2(view.put()));
            SetUpPage();
            StartCapture();
        } catch (...) {
            Fail();
        }
        return S_OK;
    }

    void Look() {
        Capture::Direct3D11CaptureFrame frame{ nullptr };
        while (auto next = pool.TryGetNextFrame()) {
            if (frame) {
                frame.Close();
            }
            frame = next;
        }
        if (!frame) {
            return;
        }
        com_ptr<ID3D11Texture2D> texture;
        const auto access = frame.Surface().as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        winrt::check_hresult(access->GetInterface(IID_PPV_ARGS(texture.put())));
        const D3D11_BOX box = { 0, 0, 0, WIDTH, HEIGHT, 1 };
        context->CopySubresourceRegion(staging.get(), 0, 0, 0, 0, texture.get(), 0, &box);
        frame.Close();
        D3D11_MAPPED_SUBRESOURCE map;
        winrt::check_hresult(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &map));
        uint32_t width;
        uint32_t height;
        making.resize(Level(~0u, width, height));
        for (uint32_t y = 0; y < HEIGHT; y++) {
            const auto* from = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(map.pData) + y * map.RowPitch);
            for (uint32_t x = 0; x < WIDTH; x++) {
                making[y * WIDTH + x] = from[x] | 0xFF000000;
            }
        }
        context->Unmap(staging.get(), 0);
        Shrink();
        std::lock_guard<std::mutex> lock(s_lock);
        s_picture.swap(making);
        s_pictureNew = true;
    }

    // The smaller sizes, each the mean of four pixels of the one before: seen from the far side of the arena the
    // screen is a third of its pixels wide.
    void Shrink() {
        uint32_t w;
        uint32_t h;
        const uint32_t* from = &making[Level(0, w, h)];
        for (uint32_t level = 1; w > 1 || h > 1; level++) {
            const uint32_t stride = w;
            const uint32_t right = w > 1;
            const uint32_t down = h > 1 ? w : 0;
            uint32_t* to = &making[Level(level, w, h)];
            for (uint32_t y = 0; y < h; y++) {
                for (uint32_t x = 0; x < w; x++) {
                    const uint32_t* p = from + y * 2 * stride + x * 2;
                    const uint32_t a = p[0], b = p[right], c = p[down], d = p[down + right];
                    const uint32_t even = (a & 0xFF00FF) + (b & 0xFF00FF) + (c & 0xFF00FF) + (d & 0xFF00FF) + 0x020002;
                    const uint32_t odd = (a >> 8 & 0xFF) + (b >> 8 & 0xFF) + (c >> 8 & 0xFF) + (d >> 8 & 0xFF) + 2;
                    to[y * w + x] = 0xFF000000 | (even >> 2 & 0xFF00FF) | (odd >> 2) << 8;
                }
            }
            from = to;
        }
    }

    // What was asked of us since the last time.
    void Obey() {
        std::vector<std::string> lines;
        {
            std::lock_guard<std::mutex> lock(s_lock);
            if (s_volumeNew) {
                s_volumeNew = false;
                lines.push_back("VOLUME|" + std::to_string(s_volume));
            }
            if (s_playNew) {
                s_playNew = false;
                if (s_play.empty() || s_playAgain) {
                    lines.push_back("STOP");
                }
                s_playAgain = false;
                if (!s_play.empty()) {
                    lines.push_back("PLAY|" + s_play + "|" + std::to_string(Seconds() - s_playZero));
                }
            }
            if (s_askNew) {
                s_askNew = false;
                lines.push_back("ASK|" + s_ask);
            }
        }
        for (const std::string& line : lines) {
            Send(line);
        }
    }

    void End() {
        ended = true;
        if (session) {
            session.Close();
        }
        if (pool) {
            pool.Close();
        }
        if (controller) {
            controller->Close();
        }
        view = nullptr;
        composition = nullptr;
        controller = nullptr;
        environment = nullptr;
        if (window) {
            DestroyWindow(window);
        }
        root = nullptr;
        compositor = nullptr;
    }
};

// Without the lock: the question nobody will answer any more.
void GiveUpAsking(int32_t error) {
    if (!s_ask.empty()) {
        s_answer = {};
        s_answer.id = s_ask;
        s_answer.error = error;
        s_hasAnswer = true;
        s_ask.clear();
        s_askNew = false;
    }
}

void Run() {
    const auto start = Find<HRESULT(WINAPI*)(int)>(L"combase.dll", "RoInitialize");
    const auto stop = Find<void(WINAPI*)()>(L"combase.dll", "RoUninitialize");
    const bool ready = start && stop && SUCCEEDED(start(0));    // RO_INIT_SINGLETHREADED
    bool failed = !ready;
    if (ready) {
        {
            const auto made = std::make_shared<Browser>();
            Browser& browser = *made;
            try {
                browser.Start();
                while (!s_quit && !browser.dead) {
                    MsgWaitForMultipleObjectsEx(1, &s_wake, TICK, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                    MSG message;
                    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                        TranslateMessage(&message);
                        DispatchMessageW(&message);
                    }
                    if (browser.pageReady) {
                        browser.Obey();
                    }
                    if (browser.pool) {
                        browser.Look();
                    }
                    std::lock_guard<std::mutex> lock(s_lock);
                    if (!s_ask.empty() && Seconds() - s_askedAt > ASK_TIMEOUT / 1000.0) {
                        GiveUpAsking(-1);
                    }
                }
            } catch (...) {
                failed = true;
            }
            failed = failed || browser.dead;
            try {
                browser.End();
            } catch (...) {
            }
        }
        stop();
    }
    std::lock_guard<std::mutex> lock(s_lock);
    s_status = {};
    s_status.state = failed ? State::Unavailable : State::Off;
    s_pictureNew = false;
    GiveUpAsking(-2);
}

// With the lock. After a failure it stays off until Close.
void NeedBrowser() {
    if (s_status.state == State::Off && !s_thread.joinable()) {
        s_status = {};
        s_status.state = State::Starting;
        s_quit = false;
        if (!s_wake) {
            s_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        }
        s_thread = std::thread(Run);
    }
    if (s_status.state == State::Unavailable) {
        GiveUpAsking(-2);
    }
    SetEvent(s_wake);
}
}

bool IsId(const char* id) {
    size_t length = 0;
    for (; id[length]; length++) {
        const char c = id[length];
        if (length >= 11 || !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) {
            return false;
        }
    }
    return length == 11;
}

std::string FindId(const std::string& text) {
    std::string word = text;
    word.erase(0, word.find_first_not_of(" \t\r\n"));
    word.erase(word.find_last_not_of(" \t\r\n") + 1);
    if (IsId(word.c_str())) {
        return word;
    }
    for (const char* site : { "youtube.com/", "youtu.be/", "youtube-nocookie.com/" }) {
        size_t at = word.find(site);
        // The site itself, not another one with the name somewhere behind it.
        if (at == std::string::npos || (at && word[at - 1] != '/' && word[at - 1] != '.') || word.find('/', word.find("//") == std::string::npos ? 0 : word.find("//") + 2) < at) {
            continue;
        }
        at += strlen(site);
        for (const char* before : { "watch?", "shorts/", "embed/", "live/", "v/" }) {
            if (!word.compare(at, strlen(before), before)) {
                at += strlen(before);
                if (*before == 'w') {
                    size_t key = word.compare(at, 2, "v=") ? word.find("&v=", at) : at;
                    if (key == std::string::npos) {
                        return "";
                    }
                    at = word.find('=', key) + 1;
                }
                break;
            }
        }
        const std::string id = word.substr(at, 11);
        const char after = at + 11 < word.size() ? word[at + 11] : 0;
        return IsId(id.c_str()) && (!after || strchr("?&#/", after)) ? id : "";
    }
    return "";
}

void Play(const std::string& id, double at) {
    if (!IsId(id.c_str())) {
        return;
    }
    std::lock_guard<std::mutex> lock(s_lock);
    s_status.id = id;
    s_status.at = s_status.length = 0.0;
    s_status.error = 0;
    if (s_status.state != State::Off && s_status.state != State::Starting && s_status.state != State::Unavailable) {
        s_status.state = State::Loading;
    }
    s_playAgain = true;
    s_pictureNew = false;
    s_play = id;
    s_playZero = Seconds() - at;
    s_playNew = true;
    NeedBrowser();
}

void Stop() {
    std::lock_guard<std::mutex> lock(s_lock);
    if (s_play.empty()) {
        return;
    }
    s_play.clear();
    s_playNew = true;
    s_pictureNew = false;
    s_status.id.clear();
    s_status.error = 0;
    if (s_status.state == State::Loading || s_status.state == State::Playing || s_status.state == State::Ended || s_status.state == State::Failed) {
        s_status.state = State::Idle;
    }
    if (s_wake) {
        SetEvent(s_wake);
    }
}

void SetVolume(int32_t percent) {
    percent = std::clamp(percent, 0, 100);
    std::lock_guard<std::mutex> lock(s_lock);
    if (percent != s_volume) {
        s_volume = percent;
        s_volumeNew = true;
        if (s_wake) {
            SetEvent(s_wake);
        }
    }
}

void Ask(const std::string& id) {
    if (!IsId(id.c_str())) {
        return;
    }
    std::lock_guard<std::mutex> lock(s_lock);
    s_ask = id;
    s_askNew = true;
    s_askedAt = Seconds();
    s_hasAnswer = false;
    NeedBrowser();
}

bool TakeAnswer(Answer& answer) {
    std::lock_guard<std::mutex> lock(s_lock);
    if (!s_hasAnswer) {
        return false;
    }
    s_hasAnswer = false;
    answer = std::move(s_answer);
    return true;
}

Status GetStatus() {
    std::lock_guard<std::mutex> lock(s_lock);
    return s_status;
}

bool TakePicture(std::vector<uint32_t>& pixels) {
    std::lock_guard<std::mutex> lock(s_lock);
    if (!s_pictureNew || s_play.empty()) {
        return false;
    }
    s_pictureNew = false;
    pixels.swap(s_picture);
    return true;
}

// Past the last level: how many pixels they are together.
uint32_t Level(uint32_t level, uint32_t& width, uint32_t& height) {
    uint32_t at = 0;
    width = WIDTH;
    height = HEIGHT;
    for (; level; level--) {
        at += width * height;
        if (width == 1 && height == 1) {
            break;
        }
        width = std::max(width / 2, 1u);
        height = std::max(height / 2, 1u);
    }
    return at;
}

void Close() {
    s_quit = true;
    if (s_thread.joinable()) {
        SetEvent(s_wake);
        s_thread.join();
    }
    std::lock_guard<std::mutex> lock(s_lock);
    s_status = {};
    s_play.clear();
    s_ask.clear();
    s_playNew = s_askNew = s_hasAnswer = s_pictureNew = false;
}
}
