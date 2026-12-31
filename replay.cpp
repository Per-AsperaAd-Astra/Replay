// Replay: держит на диске последние N минут экрана и звука, Ctrl+Alt+R сохраняет их в MP4.
// Только системные API Windows 10/11: DXGI Desktop Duplication, Media Foundation, WASAPI.
#define _WIN32_WINNT 0x0A00
#define NTDDI_VERSION 0x0A000008
#define NOMINMAX
#include <windows.h>
#include <mmreg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <d3d10.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mftransform.h>
#include <mferror.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "settings.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif

// Всё, чего может не быть в заголовках MinGW, объявлено здесь.
static const GUID kRateControl = {0x1c0608e9, 0x370c, 0x4710, {0x8a, 0x58, 0xcb, 0x61, 0x81, 0xc4, 0x24, 0x23}};
static const GUID kMeanBitRate = {0xf7222374, 0x2144, 0x4815, {0xb5, 0x50, 0xa3, 0x7f, 0x8e, 0x12, 0xee, 0x52}};
static const GUID kMaxBitRate  = {0x9651eae4, 0x39b9, 0x4ebf, {0x85, 0xef, 0xd7, 0xf4, 0x44, 0xec, 0x74, 0x65}};
static const GUID kGopSize     = {0x95f31b26, 0x95a4, 0x41aa, {0x93, 0x03, 0x24, 0x6a, 0x7f, 0xc6, 0xee, 0xf1}};
static const GUID kBFrames     = {0x8d390aac, 0xdc5c, 0x4200, {0xb5, 0x7f, 0x81, 0x4d, 0x04, 0xba, 0xba, 0xb2}};
static const GUID kLowLatency  = {0x9c27891a, 0xed7a, 0x40e1, {0x88, 0xe8, 0xb2, 0x27, 0x27, 0xa0, 0x24, 0xee}};
static const GUID kBindFlags   = {0xeacf97ad, 0x065c, 0x4408, {0xbe, 0xe3, 0xfd, 0xcb, 0xfd, 0x12, 0x8b, 0xe2}};
static const IID kIidAllocator = {0x545b3a48, 0x3283, 0x4f62, {0x86, 0x6f, 0xa6, 0x2d, 0x8f, 0x59, 0x8f, 0x9f}};
static const IID kIidDxgiBuffer = {0xe7174cfa, 0x1c9e, 0x48b1, {0x88, 0x66, 0x62, 0x62, 0x26, 0xbf, 0xc2, 0x58}};
static const IID kIidCodecApi = {0x901db4c7, 0x31ce, 0x41a2, {0x85, 0xdc, 0x8f, 0xa0, 0xbf, 0x41, 0xb8, 0xda}};
constexpr UINT32 H264_MAIN = 77, HEVC_MAIN = 1, PEAK_VBR = 1;
static const GUID kHevc = {0x43564548, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

// Порядок методов повторяет COM-интерфейсы Windows: менять его нельзя.
struct IDeviceManager : IUnknown {                 // IMFDXGIDeviceManager
    virtual HRESULT STDMETHODCALLTYPE CloseDeviceHandle(HANDLE) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetVideoService(HANDLE, REFIID, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE LockDevice(HANDLE, REFIID, void**, BOOL) = 0;
    virtual HRESULT STDMETHODCALLTYPE OpenDeviceHandle(HANDLE*) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDevice(IUnknown*, UINT) = 0;
};
struct IAllocator : IUnknown {                     // IMFVideoSampleAllocatorEx
    virtual HRESULT STDMETHODCALLTYPE SetDirectXManager(IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE UninitializeSampleAllocator() = 0;
    virtual HRESULT STDMETHODCALLTYPE InitializeSampleAllocator(DWORD, IMFMediaType*) = 0;
    virtual HRESULT STDMETHODCALLTYPE AllocateSample(IMFSample**) = 0;
    virtual HRESULT STDMETHODCALLTYPE InitializeSampleAllocatorEx(DWORD, DWORD, IMFAttributes*, IMFMediaType*) = 0;
};
struct IDxgiBuffer : IUnknown {                    // IMFDXGIBuffer
    virtual HRESULT STDMETHODCALLTYPE GetResource(REFIID, void**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetSubresourceIndex(UINT*) = 0;
};

struct ICodec : IUnknown {                         // ICodecAPI
    virtual HRESULT STDMETHODCALLTYPE IsSupported(const GUID*) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsModifiable(const GUID*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetParameterRange(const GUID*, VARIANT*, VARIANT*, VARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetParameterValues(const GUID*, VARIANT**, ULONG*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDefaultValue(const GUID*, VARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetValue(const GUID*, VARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetValue(const GUID*, VARIANT*) = 0;
};

template <class T> struct ComPtr {
    T* p = nullptr;
    ComPtr() = default;
    ComPtr(const ComPtr& o) : p(o.p) { if (p) p->AddRef(); }
    ~ComPtr() { Reset(); }
    ComPtr& operator=(const ComPtr& o) { if (o.p) o.p->AddRef(); Reset(); p = o.p; return *this; }
    void Reset() { if (p) { p->Release(); p = nullptr; } }
    void Attach(T* q) { Reset(); p = q; }
    T** operator&() { Reset(); return &p; }
    T** ReleaseAndGetAddressOf() { Reset(); return &p; }
    T* Get() const { return p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
    template <class U> HRESULT As(ComPtr<U>& out) const {
        return p->QueryInterface(__uuidof(U), (void**)out.ReleaseAndGetAddressOf());
    }
};

struct Guard {
    SRWLOCK& lock;
    explicit Guard(SRWLOCK& l) : lock(l) { AcquireSRWLockExclusive(&lock); }
    ~Guard() { ReleaseSRWLockExclusive(&lock); }
};

template <class F> static F Proc(const wchar_t* dll, const char* name) {
    HMODULE module = LoadLibraryW(dll);
    return module ? (F)(void*)GetProcAddress(module, name) : nullptr;
}

constexpr LONGLONG ONE_SEC = 10000000;           // единица времени Media Foundation: 100 нс
constexpr UINT WM_TRAY = WM_APP + 1, WM_BALLOON = WM_APP + 2;
constexpr UINT WM_OPEN_SETTINGS = WM_APP + 3, WM_SETTINGS_DONE = WM_APP + 4, WM_MENU = WM_APP + 5;
constexpr int RATE = 48000, BLOCK = 960, MIXLEN = RATE;  // кольцо микшера: 1 секунда
enum : uint32_t { REC_VIDEO = 1, REC_AUDIO = 2 };

static Config cfg;
static std::atomic<bool> g_run{true}, g_mic{false}, g_saving{false};
static HWND g_wnd;
static std::wstring g_outDir, g_tmpDir;

static SRWLOCK g_infoLock = SRWLOCK_INIT;                // параметры видеопотока для сохранения
static std::vector<BYTE> g_seq;              // SPS + PPS (для H.265 ещё VPS)
static bool g_hevc;
static UINT g_width, g_height;

static LONGLONG Now() {
    static const LONGLONG freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f.QuadPart; }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart / freq * ONE_SEC + c.QuadPart % freq * ONE_SEC / freq;
}

static void Notify(const std::wstring& text) {
    auto* copy = new std::wstring(text);
    if (!PostMessageW(g_wnd, WM_BALLOON, 0, (LPARAM)copy)) delete copy;
}

struct Failure { HRESULT hr; const wchar_t* what; };
static void Check(HRESULT hr, const wchar_t* what) { if (FAILED(hr)) throw Failure{hr, what}; }
#define CHECK(x) Check((x), L"" #x)

// ---------------------------------------------------------------- буфер на диске

struct Segment {
    std::wstring path;
    LONGLONG first = 0, last = 0;
    ~Segment() { DeleteFileW(path.c_str()); }  // файл живёт, пока он кому-то нужен
};
using Segments = std::deque<std::shared_ptr<Segment>>;

struct Rec { uint32_t kind, size, key, pad; LONGLONG time; };

class Ring {
    SRWLOCK lock = SRWLOCK_INIT;
    Segments list;
    FILE* file = nullptr;
    unsigned counter = 0;
    void Close() { if (file) { fclose(file); file = nullptr; } }
public:
    void Add(uint32_t kind, bool key, LONGLONG time, const void* data, uint32_t size) {
        Guard g(lock);
        if (file && time - list.back()->first >= 10 * ONE_SEC) Close();
        if (!file) {
            auto s = std::make_shared<Segment>();
            s->path = g_tmpDir + std::to_wstring(++counter) + L".seg";
            s->first = s->last = time;
            file = _wfopen(s->path.c_str(), L"wb");
            if (!file) return;
            list.push_back(s);
        }
        Rec r{kind, size, key ? 1u : 0u, 0, time};
        fwrite(&r, sizeof r, 1, file);
        fwrite(data, 1, size, file);
        list.back()->last = std::max(list.back()->last, time);
        const LONGLONG limit = time - (cfg.minutes * 60LL + 3) * ONE_SEC;
        while (list.size() > 1 && list.front()->last < limit) list.pop_front();
    }
    Segments Snapshot() {
        Guard g(lock);
        Close();
        return list;
    }
    void Clear() {
        Guard g(lock);
        Close();
        list.clear();
    }
};
static Ring g_ring;

// SPS и PPS из потока H.264 Annex B
static std::vector<BYTE> Headers(const BYTE* p, size_t n, bool hevc) {
    std::vector<BYTE> out;
    auto find = [&](size_t i) {
        for (; i + 3 <= n; ++i)
            if (!p[i] && !p[i + 1] && p[i + 2] == 1) return i;
        return n;
    };
    for (size_t s = find(0); s < n;) {
        size_t next = find(s + 3);
        int type = s + 3 < n ? (hevc ? (p[s + 3] >> 1) & 63 : p[s + 3] & 31) : 0;
        if (hevc ? type >= 32 && type <= 34 : type == 7 || type == 8) {  // VPS, SPS, PPS
            size_t end = next;
            while (end > s + 3 && !p[end - 1]) --end;
            const BYTE start[] = {0, 0, 0, 1};
            out.insert(out.end(), start, start + 4);
            out.insert(out.end(), p + s + 3, p + end);
        }
        s = next;
    }
    return out;
}

// ---------------------------------------------------------------- видео

static bool FindOutput(ComPtr<IDXGIAdapter1>& adapter, DXGI_OUTPUT_DESC& desc) {
    ComPtr<IDXGIFactory1> factory;
    CHECK(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    int number = 0;
    ComPtr<IDXGIAdapter1> a;
    for (UINT i = 0; factory->EnumAdapters1(i, a.ReleaseAndGetAddressOf()) == S_OK; ++i) {
        ComPtr<IDXGIOutput> o;
        for (UINT j = 0; a->EnumOutputs(j, o.ReleaseAndGetAddressOf()) == S_OK; ++j) {
            DXGI_OUTPUT_DESC d;
            o->GetDesc(&d);
            if (!d.AttachedToDesktop) continue;
            ++number;
            bool primary = d.DesktopCoordinates.left == 0 && d.DesktopCoordinates.top == 0;
            if (cfg.monitor ? number == cfg.monitor : primary) {
                adapter = a;
                desc = d;
                return true;
            }
        }
    }
    return false;
}

static void SetPair(IMFAttributes* a, const GUID& key, UINT32 high, UINT32 low) {
    a->SetUINT64(key, ((UINT64)high << 32) | low);
}

static ComPtr<IMFMediaType> VideoType(const GUID& subtype, UINT w, UINT h) {
    ComPtr<IMFMediaType> t;
    CHECK(MFCreateMediaType(&t));
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    t->SetGUID(MF_MT_SUBTYPE, subtype);
    SetPair(t.Get(), MF_MT_FRAME_SIZE, w, h);
    SetPair(t.Get(), MF_MT_FRAME_RATE, cfg.fps, 1);
    SetPair(t.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    t->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
    return t;
}

static HRESULT ConfigureEncoder(IMFTransform* enc, IDeviceManager* manager, UINT w, UINT h, bool hevc) {
    ComPtr<IMFAttributes> attr;
    HRESULT hr = enc->GetAttributes(&attr);
    if (FAILED(hr)) return hr;
    attr->SetUINT32(MF_TRANSFORM_ASYNC_UNLOCK, TRUE);
    attr->SetUINT32(kLowLatency, TRUE);   // меньше кадров в очереди = меньше памяти
    hr = enc->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, (ULONG_PTR)manager);
    if (FAILED(hr)) return hr;

    ComPtr<ICodec> api;
    if (SUCCEEDED(enc->QueryInterface(kIidCodecApi, (void**)&api))) {
        auto set = [&](const GUID& id, ULONG value) {
            VARIANT v{};
            v.vt = VT_UI4;
            v.ulVal = value;
            api->SetValue(&id, &v);          // необязательные настройки
        };
        set(kRateControl, PEAK_VBR);
        set(kMeanBitRate, cfg.kbps * 1000);
        set(kMaxBitRate, cfg.kbps * 1500);
        set(kGopSize, cfg.fps * 2);
        set(kBFrames, 0);
    }
    auto out = VideoType(hevc ? kHevc : MFVideoFormat_H264, w, h);
    out->SetUINT32(MF_MT_AVG_BITRATE, cfg.kbps * 1000);
    out->SetUINT32(MF_MT_MPEG2_PROFILE, hevc ? HEVC_MAIN : H264_MAIN);
    out->SetUINT32(MF_MT_MAX_KEYFRAME_SPACING, cfg.fps * 2);
    hr = enc->SetOutputType(0, out.Get(), 0);
    if (FAILED(hr)) return hr;
    return enc->SetInputType(0, VideoType(MFVideoFormat_NV12, w, h).Get(), 0);
}

static ComPtr<IMFTransform> CreateEncoder(IDeviceManager* manager, UINT w, UINT h, bool hevc) {
    MFT_REGISTER_TYPE_INFO info{MFMediaType_Video, hevc ? kHevc : MFVideoFormat_H264};
    IMFActivate** found = nullptr;
    UINT32 count = 0;
    CHECK(MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER,
                    nullptr, &info, &found, &count));
    // кодировщик чужой видеокарты отклонит наше устройство, тогда берётся следующий
    ComPtr<IMFTransform> result;
    HRESULT last = MF_E_TOPO_CODEC_NOT_FOUND;
    for (UINT32 i = 0; i < count; ++i) {
        if (!result) {
            ComPtr<IMFTransform> t;
            last = found[i]->ActivateObject(IID_PPV_ARGS(&t));
            if (SUCCEEDED(last)) last = ConfigureEncoder(t.Get(), manager, w, h, hevc);
            if (SUCCEEDED(last)) result = t;
            else found[i]->ShutdownObject();
        }
        found[i]->Release();
    }
    CoTaskMemFree(found);
    Check(result ? S_OK : last, Tr(L"видеокарта не приняла настройки, уменьшите разрешение или FPS",
                               L"the graphics card rejected the settings, lower the resolution or FPS"));
    return result;
}

struct Video {
    ComPtr<IDXGIAdapter1> adapter;
    DXGI_OUTPUT_DESC screen{};
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VideoDevice> vdev;
    ComPtr<ID3D11VideoContext> vctx;
    ComPtr<IDeviceManager> manager;
    ComPtr<IDXGIOutputDuplication> dup;
    ComPtr<ID3D11Texture2D> desktop, composed;
    ComPtr<ID3D11VideoProcessorEnumerator> penum;
    ComPtr<ID3D11VideoProcessor> proc;
    ComPtr<ID3D11VideoProcessorInputView> inView;
    ComPtr<IMFTransform> enc;
    ComPtr<IAllocator> alloc;
    UINT srcW = 0, srcH = 0, outW = 0, outH = 0;
    bool hevc = false;
    LONGLONG retryAt = 0;
    bool haveFrame = false;

    ~Video() {
        ComPtr<IMFShutdown> s;
        if (enc && SUCCEEDED(enc.As(s))) s->Shutdown();
    }

    void Resize(UINT w, UINT h) {
        srcW = w;
        srcH = h;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = w;
        td.Height = h;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        CHECK(dev->CreateTexture2D(&td, nullptr, desktop.ReleaseAndGetAddressOf()));
        td.MiscFlags = D3D11_RESOURCE_MISC_GDI_COMPATIBLE;  // чтобы нарисовать курсор через GDI
        CHECK(dev->CreateTexture2D(&td, nullptr, composed.ReleaseAndGetAddressOf()));

        D3D11_VIDEO_PROCESSOR_CONTENT_DESC cd{};
        cd.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
        cd.InputWidth = w;
        cd.InputHeight = h;
        cd.OutputWidth = outW;
        cd.OutputHeight = outH;
        cd.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
        CHECK(vdev->CreateVideoProcessorEnumerator(&cd, penum.ReleaseAndGetAddressOf()));
        CHECK(vdev->CreateVideoProcessor(penum.Get(), 0, proc.ReleaseAndGetAddressOf()));
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC iv{};
        iv.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        CHECK(vdev->CreateVideoProcessorInputView(composed.Get(), penum.Get(), &iv, inView.ReleaseAndGetAddressOf()));

        // сохранить пропорции, если разрешение экрана сменилось во время записи
        double k = std::min((double)outW / w, (double)outH / h);
        LONG dw = (LONG)(w * k + 0.5), dh = (LONG)(h * k + 0.5);
        RECT dst{(LONG)(outW - dw) / 2, (LONG)(outH - dh) / 2, 0, 0};
        dst.right = dst.left + dw;
        dst.bottom = dst.top + dh;
        vctx->VideoProcessorSetStreamDestRect(proc.Get(), 0, TRUE, &dst);
        vctx->VideoProcessorSetStreamAutoProcessingMode(proc.Get(), 0, FALSE);
        D3D11_VIDEO_PROCESSOR_COLOR_SPACE in{}, out{};
        out.YCbCr_Matrix = 1;  // BT.709
        out.Nominal_Range = 1;  // диапазон 16-235
        vctx->VideoProcessorSetStreamColorSpace(proc.Get(), 0, &in);
        vctx->VideoProcessorSetOutputColorSpace(proc.Get(), &out);
        D3D11_VIDEO_COLOR black{};
        black.YCbCr = {0.0625f, 0.5f, 0.5f, 1.0f};
        vctx->VideoProcessorSetOutputBackgroundColor(proc.Get(), TRUE, &black);
        haveFrame = false;
    }

    // Уменьшает кадр с сохранением пропорций, если он больше предела.
    void Limit(UINT maxW, UINT maxH) {
        if (outW > maxW) { outH = (UINT)((ULONGLONG)outH * maxW / outW); outW = maxW; }
        if (outH > maxH) { outW = (UINT)((ULONGLONG)outW * maxH / outH); outH = maxH; }
        outW &= ~1u;
        outH &= ~1u;
    }

    void Init() {
        if (!FindOutput(adapter, screen)) Check(E_FAIL, Tr(L"монитор не найден", L"monitor not found"));
        CHECK(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
                                nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx));
        ComPtr<ID3D10Multithread> mt;
        CHECK(ctx.As(mt));
        mt->SetMultithreadProtected(TRUE);
        CHECK(dev.As(vdev));
        CHECK(ctx.As(vctx));
        UINT token = 0;
        auto createManager = Proc<HRESULT(WINAPI*)(UINT*, IDeviceManager**)>(L"mfplat.dll", "MFCreateDXGIDeviceManager");
        Check(createManager ? S_OK : E_NOTIMPL, L"MFCreateDXGIDeviceManager");
        CHECK(createManager(&token, &manager));
        CHECK(manager->ResetDevice(dev.Get(), token));

        UINT w = screen.DesktopCoordinates.right - screen.DesktopCoordinates.left;
        UINT h = screen.DesktopCoordinates.bottom - screen.DesktopCoordinates.top;
        // заданные размеры берутся точно; пустой считается по пропорциям экрана
        outW = cfg.width;
        outH = cfg.height;
        if (!outW && !outH) { outW = w; outH = h; }
        else if (!outW) outW = (UINT)((ULONGLONG)w * outH / h);
        else if (!outH) outH = (UINT)((ULONGLONG)h * outW / w);
        Limit(8192, 4320);
        outW &= ~1u;
        outH &= ~1u;

        // H.264, пока хватает его пределов (уровень 5.2), иначе H.265; не вышло, пробуем другой
        ULONGLONG blocks = (ULONGLONG)((outW + 15) / 16) * ((outH + 15) / 16) * cfg.fps;
        hevc = outW > 4096 || outH > 2304 || blocks > 2073600;
        try {
            enc = CreateEncoder(manager.Get(), outW, outH, hevc);
        } catch (const Failure&) {
            hevc = !hevc;
            if (!hevc) Limit(4096, 4096);
            enc = CreateEncoder(manager.Get(), outW, outH, hevc);
        }

        using CreateAllocator = HRESULT(WINAPI*)(REFIID, void**);
        auto createAllocator = Proc<CreateAllocator>(L"mfplat.dll", "MFCreateVideoSampleAllocatorEx");
        if (!createAllocator) createAllocator = Proc<CreateAllocator>(L"mf.dll", "MFCreateVideoSampleAllocatorEx");
        Check(createAllocator ? S_OK : E_NOTIMPL, L"MFCreateVideoSampleAllocatorEx");
        CHECK(createAllocator(kIidAllocator, (void**)&alloc));
        CHECK(alloc->SetDirectXManager(manager.Get()));
        ComPtr<IMFAttributes> attr;
        CHECK(MFCreateAttributes(&attr, 1));
        attr->SetUINT32(kBindFlags, D3D11_BIND_RENDER_TARGET);
        CHECK(alloc->InitializeSampleAllocatorEx(2, 8, attr.Get(), VideoType(MFVideoFormat_NV12, outW, outH).Get()));
        Resize(w, h);
    }

    // Забирает новый кадр рабочего стола, если он есть. Иначе остаётся прошлый.
    void Grab() {
        if (!dup) {
            if (Now() < retryAt) return;
            retryAt = Now() + ONE_SEC / 2;
            ComPtr<IDXGIOutput> o;
            for (UINT j = 0; adapter->EnumOutputs(j, o.ReleaseAndGetAddressOf()) == S_OK; ++j) {
                DXGI_OUTPUT_DESC d;
                o->GetDesc(&d);
                if (wcscmp(d.DeviceName, screen.DeviceName)) continue;
                ComPtr<IDXGIOutput1> o1;
                if (SUCCEEDED(o.As(o1)) && SUCCEEDED(o1->DuplicateOutput(dev.Get(), &dup))) screen = d;
                break;
            }
            if (!dup) return;  // экран UAC, блокировка и т. п.
        }
        DXGI_OUTDUPL_FRAME_INFO info;
        ComPtr<IDXGIResource> res;
        HRESULT hr = dup->AcquireNextFrame(0, &info, &res);
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) return;
        if (FAILED(hr)) { dup.Reset(); return; }
        ComPtr<ID3D11Texture2D> tex;
        if ((info.LastPresentTime.QuadPart || !haveFrame) && SUCCEEDED(res.As(tex))) {
            D3D11_TEXTURE2D_DESC d;
            tex->GetDesc(&d);
            if (d.Width != srcW || d.Height != srcH) Resize(d.Width, d.Height);
            ctx->CopyResource(desktop.Get(), tex.Get());
            haveFrame = true;
        }
        dup->ReleaseFrame();
    }

    void DrawCursor() {
        CURSORINFO ci{sizeof ci};
        ICONINFO ii{};
        if (!GetCursorInfo(&ci) || !(ci.flags & CURSOR_SHOWING) || !GetIconInfo(ci.hCursor, &ii)) return;
        ComPtr<IDXGISurface1> surface;
        HDC dc;
        if (SUCCEEDED(composed.As(surface)) && SUCCEEDED(surface->GetDC(FALSE, &dc))) {
            DrawIconEx(dc, ci.ptScreenPos.x - (int)ii.xHotspot - screen.DesktopCoordinates.left,
                       ci.ptScreenPos.y - (int)ii.yHotspot - screen.DesktopCoordinates.top,
                       ci.hCursor, 0, 0, 0, nullptr, DI_NORMAL);
            surface->ReleaseDC(nullptr);
        }
        if (ii.hbmMask) DeleteObject(ii.hbmMask);
        if (ii.hbmColor) DeleteObject(ii.hbmColor);
    }

    bool Submit(LONGLONG time) {
        ComPtr<IMFSample> sample;
        if (FAILED(alloc->AllocateSample(&sample))) return false;  // все кадры заняты: пропуск
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IDxgiBuffer> dxgi;
        ComPtr<ID3D11Texture2D> nv12;
        UINT slice = 0;
        CHECK(sample->GetBufferByIndex(0, &buffer));
        CHECK(buffer->QueryInterface(kIidDxgiBuffer, (void**)&dxgi));
        CHECK(dxgi->GetResource(__uuidof(ID3D11Texture2D), (void**)&nv12));
        CHECK(dxgi->GetSubresourceIndex(&slice));

        ctx->CopyResource(composed.Get(), desktop.Get());
        DrawCursor();

        D3D11_TEXTURE2D_DESC td;
        nv12->GetDesc(&td);
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ov{};
        if (td.ArraySize > 1) {
            ov.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2DARRAY;
            ov.Texture2DArray.FirstArraySlice = slice;
            ov.Texture2DArray.ArraySize = 1;
        } else {
            ov.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
        }
        ComPtr<ID3D11VideoProcessorOutputView> outView;
        CHECK(vdev->CreateVideoProcessorOutputView(nv12.Get(), penum.Get(), &ov, &outView));
        D3D11_VIDEO_PROCESSOR_STREAM stream{};
        stream.Enable = TRUE;
        stream.pInputSurface = inView.Get();
        CHECK(vctx->VideoProcessorBlt(proc.Get(), outView.Get(), 0, 1, &stream));

        ComPtr<IMF2DBuffer> flat;
        DWORD length = 0;
        if (SUCCEEDED(buffer.As(flat)) && SUCCEEDED(flat->GetContiguousLength(&length)))
            buffer->SetCurrentLength(length);
        sample->SetSampleTime(time);
        sample->SetSampleDuration(ONE_SEC / cfg.fps);
        CHECK(enc->ProcessInput(0, sample.Get(), 0));
        return true;
    }

    void Output() {
        MFT_OUTPUT_DATA_BUFFER out{};
        DWORD status = 0;
        HRESULT hr = enc->ProcessOutput(0, 1, &out, &status);
        if (out.pEvents) out.pEvents->Release();
        ComPtr<IMFSample> sample;
        sample.Attach(out.pSample);
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
            ComPtr<IMFMediaType> type;
            CHECK(enc->GetOutputAvailableType(0, 0, &type));
            CHECK(enc->SetOutputType(0, type.Get(), 0));
            return;
        }
        CHECK(hr);
        if (!sample) return;
        LONGLONG time = 0;
        CHECK(sample->GetSampleTime(&time));
        UINT32 clean = 0;
        sample->GetUINT32(MFSampleExtension_CleanPoint, &clean);
        bool key = clean != 0;
        ComPtr<IMFMediaBuffer> buffer;
        CHECK(sample->ConvertToContiguousBuffer(&buffer));
        BYTE* data;
        DWORD size;
        CHECK(buffer->Lock(&data, nullptr, &size));
        if (key) {
            auto h = Headers(data, size, hevc);
            if (h.empty()) {
                ComPtr<IMFMediaType> type;
                UINT32 n = 0;
                if (SUCCEEDED(enc->GetOutputCurrentType(0, &type)) &&
                    SUCCEEDED(type->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER, &n)) && n) {
                    h.resize(n);
                    type->GetBlob(MF_MT_MPEG_SEQUENCE_HEADER, h.data(), n, nullptr);
                }
            }
            if (!h.empty()) {
                Guard g(g_infoLock);
                g_seq = h;
            }
        }
        g_ring.Add(REC_VIDEO, key, time, data, size);
        buffer->Unlock();
    }

    void Run(HANDLE timer) {
        ComPtr<IMFMediaEventGenerator> events;
        CHECK(enc.As(events));
        {
            Guard g(g_infoLock);
            g_seq.clear();
            g_width = outW;
            g_hevc = hevc;
            g_height = outH;
        }
        g_ring.Clear();  // новый кодировщик: старые кадры с ним несовместимы
        CHECK(enc->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0));
        CHECK(enc->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0));

        const LONGLONG step = ONE_SEC / cfg.fps;
        LONGLONG next = Now();
        int wanted = 0;  // сколько кадров кодировщик готов принять
        while (g_run) {
            for (;;) {
                ComPtr<IMFMediaEvent> ev;
                HRESULT hr = events->GetEvent(MF_EVENT_FLAG_NO_WAIT, &ev);
                if (hr == MF_E_NO_EVENTS_AVAILABLE) break;
                CHECK(hr);
                MediaEventType type;
                HRESULT status;
                CHECK(ev->GetType(&type));
                CHECK(ev->GetStatus(&status));
                CHECK(status);
                if ((DWORD)type == 601) ++wanted;           // METransformNeedInput
                else if ((DWORD)type == 602) Output();      // METransformHaveOutput
            }
            LONGLONG now = Now();
            if (now < next) {
                LARGE_INTEGER due;
                due.QuadPart = -(next - now);
                SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
                WaitForSingleObject(timer, 100);
                continue;
            }
            if (wanted <= 0 && now - next < step) {
                LARGE_INTEGER due;
                due.QuadPart = -ONE_SEC / 1000;
                SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
                WaitForSingleObject(timer, 100);
                continue;
            }
            next += step;
            if (now - next > ONE_SEC) next = now + step;  // после сна компьютера
            CHECK(dev->GetDeviceRemovedReason());
            if (wanted > 0) {
                Grab();
                if (Submit(now)) --wanted;
            }
        }
    }
};

static DWORD WINAPI VideoThread(void*) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    bool reported = false;
    while (g_run) {
        try {
            Video v;
            v.Init();
            reported = false;
            v.Run(timer);
        } catch (const Failure& f) {
            if (!reported) {
                wchar_t text[256];
                wsprintfW(text, Tr(L"Ошибка видеозаписи 0x%08X: %.180s", L"Video capture error 0x%08X: %.180s"), (unsigned)f.hr, f.what);
                Notify(text);
                reported = true;
            }
            for (int i = 0; i < 20 && g_run; ++i) Sleep(100);
        }
    }
    CloseHandle(timer);
    CoUninitialize();
    return 0;
}

// ---------------------------------------------------------------- звук

struct Source {
    EDataFlow flow;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    std::wstring id;
    LONGLONG next = -1;

    explicit Source(EDataFlow f) : flow(f) {}

    void Close() {
        if (client) client->Stop();
        capture.Reset();
        client.Reset();
        id.clear();
        next = -1;
    }

    // Открывает устройство по умолчанию; переоткрывает, если пользователь его сменил.
    bool Sync(IMMDeviceEnumerator* devices) {
        ComPtr<IMMDevice> device;
        LPWSTR raw = nullptr;
        if (FAILED(devices->GetDefaultAudioEndpoint(flow, eConsole, &device)) || FAILED(device->GetId(&raw))) {
            Close();
            return false;
        }
        std::wstring current = raw;
        CoTaskMemFree(raw);
        if (client && current == id) return true;
        Close();
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM, 2, RATE, RATE * 4, 4, 16, 0};
        DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (flow == eRender) flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client)) ||
            FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, ONE_SEC / 5, 0, &fmt, nullptr)) ||
            FAILED(client->GetService(IID_PPV_ARGS(&capture))) || FAILED(client->Start())) {
            Close();
            return false;
        }
        id = current;
        return true;
    }

    void Read(int32_t* mix, LONGLONG origin, LONGLONG emitted) {
        UINT32 packet = 0;
        HRESULT hr = S_OK;
        while (capture && SUCCEEDED(hr = capture->GetNextPacketSize(&packet)) && packet) {
            BYTE* data;
            UINT32 frames;
            DWORD flags;
            UINT64 qpc = 0;
            hr = capture->GetBuffer(&data, &frames, &flags, nullptr, &qpc);
            if (FAILED(hr)) break;
            LONGLONG pos = ((LONGLONG)qpc - origin) * 48 / 10000;  // номер сэмпла на общей шкале
            if (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) pos = next;
            if (next < 0 || llabs(pos - next) > RATE / 25) next = pos;
            if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                const int16_t* s = (const int16_t*)data;
                for (UINT32 i = 0; i < frames; ++i) {
                    LONGLONG at = next + i;
                    if (at < emitted || at >= emitted + MIXLEN) continue;
                    size_t k = (size_t)(at % MIXLEN) * 2;
                    mix[k] += s[i * 2];
                    mix[k + 1] += s[i * 2 + 1];
                }
            }
            next += frames;
            capture->ReleaseBuffer(frames);
        }
        if (FAILED(hr)) Close();
    }
};

static DWORD WINAPI AudioThread(void*) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    {
        ComPtr<IMMDeviceEnumerator> devices;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices)))) {
            Source system(eRender), mic(eCapture);
            std::vector<int32_t> mix(MIXLEN * 2, 0);
            int16_t pcm[BLOCK * 2];
            const LONGLONG origin = Now();
            LONGLONG emitted = 0, checkAt = 0;
            bool micWarned = false;
            while (g_run) {
                if (Now() >= checkAt) {
                    checkAt = Now() + ONE_SEC;
                    system.Sync(devices.Get());
                    if (!g_mic) {
                        mic.Close();
                        micWarned = false;
                    } else if (!mic.Sync(devices.Get()) && !micWarned) {
                        Notify(Tr(L"Микрофон недоступен. Проверьте устройство и настройки конфиденциальности Windows.",
                                  L"Microphone unavailable. Check the device and Windows privacy settings."));
                        micWarned = true;
                    }
                }
                system.Read(mix.data(), origin, emitted);
                mic.Read(mix.data(), origin, emitted);

                LONGLONG now = (Now() - origin) * 48 / 10000;
                if (now - emitted > 5 * RATE) {  // после сна компьютера
                    std::fill(mix.begin(), mix.end(), 0);
                    emitted = now / BLOCK * BLOCK - RATE / 5;
                }
                while (emitted + BLOCK <= now - RATE / 5) {
                    for (int i = 0; i < BLOCK * 2; ++i) {
                        int32_t& v = mix[(size_t)(emitted % MIXLEN) * 2 + i];
                        pcm[i] = (int16_t)std::max(-32768, std::min(32767, (int)v));
                        v = 0;
                    }
                    g_ring.Add(REC_AUDIO, false, origin + emitted * 10000 / 48, pcm, sizeof pcm);
                    emitted += BLOCK;
                }
                Sleep(20);
            }
            system.Close();
            mic.Close();
        }
    }
    CoUninitialize();
    return 0;
}

// ---------------------------------------------------------------- сохранение в MP4

template <class F>
static void ForEachRecord(const Segments& list, F&& fn) {
    for (auto& segment : list) {
        FILE* f = _wfopen(segment->path.c_str(), L"rb");
        if (!f) continue;
        std::unique_ptr<FILE, int (*)(FILE*)> closer(f, fclose);  // закрыть и при исключении
        Rec r;
        while (fread(&r, sizeof r, 1, f) == 1 && r.size < 64u * 1024 * 1024) {
            long after = ftell(f) + (long)r.size;
            fn(r, f);
            if (fseek(f, after, SEEK_SET)) break;
        }
    }
}

static void WriteSample(IMFSinkWriter* writer, DWORD stream, const std::vector<BYTE>& data,
                        LONGLONG time, LONGLONG duration, bool key) {
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMFSample> sample;
    BYTE* p;
    CHECK(MFCreateMemoryBuffer((DWORD)data.size(), &buffer));
    CHECK(buffer->Lock(&p, nullptr, nullptr));
    memcpy(p, data.data(), data.size());
    buffer->Unlock();
    buffer->SetCurrentLength((DWORD)data.size());
    CHECK(MFCreateSample(&sample));
    sample->AddBuffer(buffer.Get());
    sample->SetSampleTime(time);
    sample->SetSampleDuration(duration);
    if (key) sample->SetUINT32(MFSampleExtension_CleanPoint, TRUE);
    CHECK(writer->WriteSample(stream, sample.Get()));
}

static ComPtr<IMFMediaType> AudioType(const GUID& subtype, UINT bytesPerSecond) {
    ComPtr<IMFMediaType> t;
    CHECK(MFCreateMediaType(&t));
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    t->SetGUID(MF_MT_SUBTYPE, subtype);
    t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, RATE);
    t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    t->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, bytesPerSecond);
    return t;
}

static void SaveMp4(const Segments& list, LONGLONG from, const std::wstring& path) {
    LONGLONG start = -1;
    ForEachRecord(list, [&](const Rec& r, FILE*) {
        if (start < 0 && r.kind == REC_VIDEO && r.key && r.time >= from) start = r.time;
    });
    Check(start < 0 ? E_FAIL : S_OK, Tr(L"запись ещё не накоплена, подождите пару секунд", L"nothing recorded yet, wait a few seconds"));

    std::vector<BYTE> seq;
    UINT w, h;
    bool hevc;
    {
        Guard g(g_infoLock);
        seq = g_seq;
        hevc = g_hevc;
        w = g_width;
        h = g_height;
    }
    Check(seq.empty() ? E_FAIL : S_OK, Tr(L"нет заголовков видео", L"no video headers"));

    ComPtr<IMFAttributes> attr;
    CHECK(MFCreateAttributes(&attr, 1));
    attr->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
    ComPtr<IMFSinkWriter> writer;
    CHECK(MFCreateSinkWriterFromURL(path.c_str(), nullptr, attr.Get(), &writer));

    auto video = VideoType(hevc ? kHevc : MFVideoFormat_H264, w, h);
    video->SetUINT32(MF_MT_AVG_BITRATE, cfg.kbps * 1000);
    video->SetUINT32(MF_MT_MPEG2_PROFILE, hevc ? HEVC_MAIN : H264_MAIN);
    video->SetBlob(MF_MT_MPEG_SEQUENCE_HEADER, seq.data(), (UINT32)seq.size());
    DWORD vs, as;
    CHECK(writer->AddStream(video.Get(), &vs));
    CHECK(writer->SetInputMediaType(vs, video.Get(), nullptr));  // видео копируется без перекодирования
    CHECK(writer->AddStream(AudioType(MFAudioFormat_AAC, 20000).Get(), &as));
    auto pcm = AudioType(MFAudioFormat_PCM, RATE * 4);
    pcm->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    CHECK(writer->SetInputMediaType(as, pcm.Get(), nullptr));
    CHECK(writer->BeginWriting());

    // Звук пишется на диск чуть позже видео, поэтому видеокадры ждут его в короткой очереди.
    struct Frame { LONGLONG time; bool key; std::vector<BYTE> data; };
    std::deque<Frame> queue;
    auto flush = [&](LONGLONG upTo, size_t keep) {
        while (!queue.empty() && (queue.front().time <= upTo || queue.size() > keep)) {
            const Frame& f = queue.front();
            LONGLONG duration = queue.size() > 1 ? queue[1].time - f.time : ONE_SEC / cfg.fps;
            WriteSample(writer.Get(), vs, f.data, f.time - start, duration, f.key);
            queue.pop_front();
        }
    };
    std::vector<BYTE> data;
    ForEachRecord(list, [&](const Rec& r, FILE* f) {
        if (r.time < start) return;
        data.resize(r.size);
        if (fread(data.data(), 1, r.size, f) != r.size) return;
        if (r.kind == REC_VIDEO) {
            if (r.time == start && Headers(data.data(), data.size(), hevc).empty())
                data.insert(data.begin(), seq.begin(), seq.end());
            queue.push_back({r.time, r.key != 0, data});
            flush(-1, cfg.fps * 2);
        } else {
            flush(r.time, cfg.fps * 2);
            WriteSample(writer.Get(), as, data, r.time - start, BLOCK * ONE_SEC / RATE, false);
        }
    });
    flush(MAXLONGLONG, 0);
    CHECK(writer->Finalize());
}

static DWORD WINAPI SaveThread(void*) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    wsprintfW(name, L"replay_%04d-%02d-%02d_%02d-%02d-%02d.mp4",
               t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::wstring path = g_outDir + name;
    const LONGLONG from = Now() - cfg.minutes * 60LL * ONE_SEC;
    SHCreateDirectoryExW(nullptr, TrimSlash(g_outDir).c_str(), nullptr);
    try {
        SaveMp4(g_ring.Snapshot(), from, path);
        Notify(std::wstring(Tr(L"Сохранено: ", L"Saved: ")) + name);
        MessageBeep(MB_ICONASTERISK);
    } catch (const Failure& f) {
        DeleteFileW(path.c_str());
        wchar_t text[256];
        wsprintfW(text, Tr(L"Не удалось сохранить (0x%08X): %.180s", L"Saving failed (0x%08X): %.180s"), (unsigned)f.hr, f.what);
        Notify(text);
    }
    CoUninitialize();
    g_saving = false;
    return 0;
}

// ---------------------------------------------------------------- трей и запуск

static HANDLE g_saver;

static void Join(HANDLE& thread) {
    if (!thread) return;
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    thread = nullptr;
}
static NOTIFYICONDATAW g_icon;
static UINT g_taskbarCreated;

static void Save() {
    if (g_saving.exchange(true)) return;
    Join(g_saver);
    g_saver = CreateThread(nullptr, 0, SaveThread, nullptr, 0, nullptr);
    if (!g_saver) g_saving = false;
}

static HANDLE g_video, g_audio;
static bool g_settingsOpen;

static void StartRecording() {
    g_run = true;
    g_video = CreateThread(nullptr, 0, VideoThread, nullptr, 0, nullptr);
    g_audio = CreateThread(nullptr, 0, AudioThread, nullptr, 0, nullptr);
}

static void StopRecording() {
    g_run = false;
    Join(g_video);
    Join(g_audio);
    g_ring.Clear();
}

// Создаёт папку для временных файлов и убирает остатки после аварийного завершения.
static void PrepareTemp() {
    g_tmpDir = AddSlash(cfg.tmpDir) + L"ReplayBuffer\\";
    SHCreateDirectoryExW(nullptr, TrimSlash(g_tmpDir).c_str(), nullptr);
    if (GetFileAttributesW(g_tmpDir.c_str()) == INVALID_FILE_ATTRIBUTES) {
        Notify(Tr(L"Папка временных файлов недоступна, используется системная.",
                  L"Temporary folder is unavailable, using the system one."));
        g_tmpDir = AddSlash(DefaultTmpDir()) + L"ReplayBuffer\\";
        CreateDirectoryW(g_tmpDir.c_str(), nullptr);
    }
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW((g_tmpDir + L"*.seg").c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) return;
    do DeleteFileW((g_tmpDir + fd.cFileName).c_str());
    while (FindNextFileW(find, &fd));
    FindClose(find);
}

static void UnregisterKeys() {
    UnregisterHotKey(g_wnd, 1);
    UnregisterHotKey(g_wnd, 2);
}

static void RegisterKeys() {
    const DWORD keys[] = {cfg.keySave, cfg.keyExit};
    for (int i = 0; i < 2; ++i) {
        if (!(keys[i] & 0xFF)) continue;
        if (!RegisterHotKey(g_wnd, i + 1, ((keys[i] >> 8) & 0xFF) | MOD_NOREPEAT, keys[i] & 0xFF))
            Notify(KeyName(keys[i]) + Tr(L" занято другой программой. Выберите другое сочетание в настройках.",
                                         L" is used by another program. Choose another hotkey in settings."));
    }
}

static void SetTip() {
    std::wstring tip = L"Replay: " + KeyName(cfg.keySave) + Tr(L" сохраняет запись", L" saves the replay");
    lstrcpynW(g_icon.szTip, tip.c_str(), ARRAYSIZE(g_icon.szTip));
}

static void AddIcon() {
    g_icon = {};
    g_icon.cbSize = sizeof g_icon;
    g_icon.hWnd = g_wnd;
    g_icon.uID = 1;
    g_icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_icon.uCallbackMessage = WM_TRAY;
    g_icon.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    SetTip();
    Shell_NotifyIconW(NIM_ADD, &g_icon);
}

static DWORD WINAPI WaitSettings(void* process) {
    WaitForSingleObject(process, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(process, &code);
    CloseHandle(process);
    PostMessageW(g_wnd, WM_SETTINGS_DONE, code == EXIT_SAVED, 0);
    return 0;
}

static void OpenSettings() {
    if (g_settingsOpen) {
        if (HWND open = FindWindowW(kSettingsClass, nullptr)) SetForegroundWindow(open);
        return;
    }
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring line = L"\"" + std::wstring(exe) + L"\" --settings";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, &line[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        Notify(Tr(L"Не удалось открыть настройки.", L"Could not open settings."));
        return;
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    UnregisterKeys();  // чтобы в окне можно было назначить те же сочетания
    g_settingsOpen = true;
    HANDLE waiter = CreateThread(nullptr, 0, WaitSettings, pi.hProcess, 0, nullptr);
    if (waiter) CloseHandle(waiter);
}

// Применяет настройки без перезапуска программы.
static void Reload() {
    Join(g_saver);
    Config next = ReadConfig();
    // буфер сбрасывается, только если изменилось то, что влияет на саму запись
    bool restart = next.fps != cfg.fps || next.kbps != cfg.kbps || next.width != cfg.width ||
                   next.height != cfg.height || next.monitor != cfg.monitor || next.tmpDir != cfg.tmpDir;
    if (restart) StopRecording();
    cfg = next;
    g_lang = cfg.lang;
    g_mic = cfg.mic != 0;
    g_outDir = AddSlash(cfg.outDir);
    if (restart) {
        PrepareTemp();
        StartRecording();
    }
    SetTip();
    g_icon.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &g_icon);
    g_icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
}

static void Menu() {
    std::wstring save = Tr(L"Сохранить последние ", L"Save the last ") + std::to_wstring(cfg.minutes) +
                        Tr(L" мин", L" min");
    tray::Show(g_wnd, WM_MENU, cfg.theme, {
        {1, save, KeyName(cfg.keySave), false},
        {2, Tr(L"Записывать микрофон", L"Record microphone"), L"", g_mic.load()},
        {0, L"", L"", false},
        {3, Tr(L"Открыть папку с записями", L"Open replays folder"), L"", false},
        {4, Tr(L"Настройки…", L"Settings…"), L"", false},
        {5, Tr(L"Выйти без сохранения", L"Exit without saving"), KeyName(cfg.keyExit), false},
    });
}

static void MenuCommand(int cmd) {
    if (cmd == 1) Save();
    if (cmd == 2) {
        g_mic = !g_mic;
        cfg.mic = g_mic;
        WriteInt(L"mic", cfg.mic);
    }
    if (cmd == 3) {
        SHCreateDirectoryExW(nullptr, cfg.outDir.c_str(), nullptr);
        ShellExecuteW(nullptr, L"open", cfg.outDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    if (cmd == 4) OpenSettings();
    if (cmd == 5) DestroyWindow(g_wnd);
}

static LRESULT CALLBACK WndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_HOTKEY) {
        if (wp == 1) Save();
        if (wp == 2) DestroyWindow(wnd);
        return 0;
    }
    if (msg == WM_TRAY) {
        if (lp == WM_LBUTTONDBLCLK) OpenSettings();
        if (lp == WM_RBUTTONUP) Menu();
        return 0;
    }
    if (msg == WM_MENU) {
        MenuCommand((int)wp);
        return 0;
    }
    if (msg == WM_OPEN_SETTINGS) {
        OpenSettings();
        return 0;
    }
    if (msg == WM_SETTINGS_DONE) {
        g_settingsOpen = false;
        if (wp) Reload();
        RegisterKeys();
        return 0;
    }
    if (msg == WM_BALLOON) {
        std::unique_ptr<std::wstring> text((std::wstring*)lp);
        NOTIFYICONDATAW n = g_icon;
        n.uFlags = NIF_INFO;
        lstrcpynW(n.szInfo, text->c_str(), ARRAYSIZE(n.szInfo));
        lstrcpynW(n.szInfoTitle, L"Replay", ARRAYSIZE(n.szInfoTitle));
        Shell_NotifyIconW(NIM_MODIFY, &n);
        return 0;
    }
    if (msg == WM_DESTROY) {
        tray::Close();
        if (g_settingsOpen)
            if (HWND open = FindWindowW(kSettingsClass, nullptr)) PostMessageW(open, WM_CLOSE, 0, 0);
        UnregisterKeys();
        Shell_NotifyIconW(NIM_DELETE, &g_icon);
        PostQuitMessage(0);
        return 0;
    }
    if (g_taskbarCreated && msg == g_taskbarCreated) AddIcon();  // перезапуск Проводника
    return DefWindowProcW(wnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
    if (wcsstr(GetCommandLineW(), L"\" --settings") || wcsstr(GetCommandLineW(), L".exe --settings"))
        return ui::Run(instance);
    CreateMutexW(nullptr, TRUE, L"Local\\ReplayBufferApp");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {  // повторный запуск открывает настройки
        AllowSetForegroundWindow(ASFW_ANY);
        if (HWND running = FindWindowW(L"ReplayWindow", nullptr)) PostMessageW(running, WM_OPEN_SETTINGS, 0, 0);
        return 0;
    }
    auto setDpi = Proc<BOOL(WINAPI*)(HANDLE)>(L"user32.dll", "SetProcessDpiAwarenessContext");
    if (setDpi) setDpi((HANDLE)-4);  // координаты курсора в физических пикселях
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g_lang = ReadConfig().lang;
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
        MessageBoxW(nullptr, Tr(L"Media Foundation недоступна (в Windows N установите Media Feature Pack).",
                           L"Media Foundation is unavailable (on Windows N install the Media Feature Pack)."), L"Replay", MB_ICONERROR);
        return 1;
    }
    const bool firstRun = !HasSettings();
    if (firstRun) WriteInt(L"mic", 0);
    cfg = ReadConfig();
    g_lang = cfg.lang;
    g_mic = cfg.mic != 0;
    g_outDir = AddSlash(cfg.outDir);

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = L"ReplayWindow";
    RegisterClassW(&wc);
    g_wnd = CreateWindowW(wc.lpszClassName, L"Replay", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    AddIcon();
    PrepareTemp();
    RegisterKeys();
    StartRecording();
    if (firstRun) OpenSettings();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    StopRecording();
    Join(g_saver);
    g_ring.Clear();
    MFShutdown();
    CoUninitialize();
    return 0;
}
