// Windows external GUI benchmark harness (Win32 + D3D11 + Windows Graphics Capture).
// Measures unmodified GUI apps from outside: real Win32 SendInput, real DWM/WGC frame capture
// with pixel verification, QueryProcessCycleTime CPU work, and working-set / private memory.

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mmsystem.h>
#include <psapi.h>
#include <roapi.h>
#include <winstring.h>
#include <wrl/client.h>
#include <wrl/event.h>
#include <wrl/implements.h>
#include <wrl/wrappers/corewrappers.h>
#include <inspectable.h>
#include <intrin.h>

#include <windows.foundation.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.h>
#include <windows.graphics.directx.direct3d11.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;

namespace WGC = ABI::Windows::Graphics::Capture;
namespace WGD = ABI::Windows::Graphics::DirectX;
namespace WGD3D = ABI::Windows::Graphics::DirectX::Direct3D11;
namespace WF = ABI::Windows::Foundation;

// ---- Timing helpers -------------------------------------------------------------------------

static int64_t QpcFreq()
{
    static int64_t f = []() {
        LARGE_INTEGER li{};
        QueryPerformanceFrequency(&li);
        return li.QuadPart;
    }();
    return f;
}

// Monotonic time in 100-nanosecond ticks (matches Windows TimeSpan / SystemRelativeTime).
static int64_t Now100ns()
{
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    const int64_t freq = QpcFreq();
    // Avoid overflow: split seconds and remainder.
    const int64_t secs = li.QuadPart / freq;
    const int64_t rem = li.QuadPart % freq;
    return secs * 10000000LL + (rem * 10000000LL) / freq;
}

static double NowMs() { return (double)Now100ns() / 10000.0; }

static void SleepPreciseMs(double ms)
{
    if (ms <= 0.0) return;
    const double target = NowMs() + ms;
    while (true)
    {
        double rem = target - NowMs();
        if (rem <= 0.0) break;
        if (rem > 2.5) Sleep((DWORD)(rem - 1.5));
        else SwitchToThread();
    }
}

struct ProcessCpuSample
{
    uint64_t cycles = 0;
    uint64_t tsc = 0;
    double wallS = 0.0;
};

static ProcessCpuSample SampleProcessCpu(HANDLE proc)
{
    ProcessCpuSample s{};
    QueryProcessCycleTime(proc, &s.cycles);
    s.tsc = __rdtsc();
    s.wallS = NowMs() / 1000.0;
    return s;
}

static double CpuMsBetween(const ProcessCpuSample& a, const ProcessCpuSample& b)
{
    const double dt = b.wallS - a.wallS;
    if (dt <= 0.0 || b.tsc <= a.tsc || b.cycles < a.cycles) return 0.0;
    const double tscHz = (double)(b.tsc - a.tsc) / dt;
    return (double)(b.cycles - a.cycles) / tscHz * 1000.0;
}

struct MemStats
{
    double workingSetMb = 0.0;
    double privateMb = 0.0;
};

static MemStats SampleMemory(HANDLE proc)
{
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (!K32GetProcessMemoryInfo(proc, (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc))) return {};
    constexpr double mb = 1024.0 * 1024.0;
    return { (double)pmc.WorkingSetSize / mb, (double)pmc.PrivateUsage / mb };
}

static double Percentile(std::vector<double> v, double p)
{
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    size_t idx = (size_t)std::floor(p * (double)(v.size() - 1) + 0.5);
    if (idx >= v.size()) idx = v.size() - 1;
    return v[idx];
}

// ---- Display refresh rate -------------------------------------------------------------------

static double QueryDisplayHz()
{
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 0)
    {
        return (double)dm.dmDisplayFrequency;
    }
    return 60.0;
}

// ---- Spec geometry (from zortax/gui-bench runner/src/dashboard.rs) --------------------------

struct CheckPt
{
    int x, y;
    uint32_t rgb;
    const char* name;
};

static const CheckPt kAppChecks[] = {
    { 120, 600, 0x111827, "sidebar" },
    { 600, 10, 0xffffff, "topbar" },
    { 252, 400, 0xf3f4f6, "content_pad" },
    { 700, 104, 0xffffff, "kpi_card" },
    { 500, 250, 0xffffff, "chart_card" },
    { 1100, 574, 0xf9fafb, "orders_hdr" },
    { 1060, 674, 0xffffff, "order_row1" },
    { 200, 232, 0x111827, "nav_idle" },
    { 200, 100, 0x1f2937, "nav_active" },
};

static const CheckPt kListChecks[] = {
    { 1100, 22, 0xf9fafb, "list_hdr" },
    { 560, 70, 0xffffff, "list_row0" },
    { 560, 122, 0xffffff, "list_row1" },
    { 560, 95, 0xf3f4f6, "list_rule0" },
};

struct Roi
{
    int x, y, w, h;
};

// ---- Window helpers -------------------------------------------------------------------------

struct FindHwndCtx
{
    DWORD pid;
    HWND found;
};

static BOOL CALLBACK EnumWindowsForPid(HWND hwnd, LPARAM lp)
{
    auto* ctx = (FindHwndCtx*)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->pid) return TRUE;
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right - rc.left >= 200 && rc.bottom - rc.top >= 200)
    {
        ctx->found = hwnd;
        return FALSE;
    }
    return TRUE;
}

static HWND WaitForWindow(DWORD pid, HANDLE proc, double timeoutMs)
{
    const double deadline = NowMs() + timeoutMs;
    while (NowMs() < deadline)
    {
        if (WaitForSingleObject(proc, 0) == WAIT_OBJECT_0) return nullptr;
        FindHwndCtx ctx{ pid, nullptr };
        EnumWindows(EnumWindowsForPid, (LPARAM)&ctx);
        if (ctx.found) return ctx.found;
        Sleep(1);
    }
    return nullptr;
}

struct ClientGeom
{
    int screenX = 0, screenY = 0; // top-left of client area on screen (physical px)
    int clientW = 0, clientH = 0; // client area size (physical px)
    int cropX = 0, cropY = 0;     // offset of client area inside WGC captured window texture
    double scaleX = 1.0, scaleY = 1.0;
};

static ClientGeom ReadClientGeom(HWND hwnd, int logicalW = 1280, int logicalH = 800)
{
    ClientGeom g{};
    RECT client{};
    GetClientRect(hwnd, &client);
    POINT origin{ 0, 0 };
    ClientToScreen(hwnd, &origin);

    RECT ext{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &ext, sizeof(ext))))
    {
        GetWindowRect(hwnd, &ext);
    }

    g.screenX = origin.x;
    g.screenY = origin.y;
    g.clientW = client.right - client.left;
    g.clientH = client.bottom - client.top;
    g.cropX = std::max(0, (int)(origin.x - ext.left));
    g.cropY = std::max(0, (int)(origin.y - ext.top));
    g.scaleX = (logicalW > 0 && g.clientW > 0) ? (double)g.clientW / (double)logicalW : 1.0;
    g.scaleY = (logicalH > 0 && g.clientH > 0) ? (double)g.clientH / (double)logicalH : 1.0;
    return g;
}

static void BringWindowToFront(HWND hwnd)
{
    SetWindowPos(hwnd, HWND_TOPMOST, 40, 40, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    HWND fg = GetForegroundWindow();
    DWORD fgTid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    DWORD curTid = GetCurrentThreadId();
    if (fgTid && fgTid != curTid) AttachThreadInput(curTid, fgTid, TRUE);
    SetForegroundWindow(hwnd);
    BringWindowToTop(hwnd);
    if (fgTid && fgTid != curTid) AttachThreadInput(curTid, fgTid, FALSE);
}

static void SetClientSizeLogical(HWND hwnd, int logicalW, int logicalH)
{
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    RECT wr{}, cr{};
    GetWindowRect(hwnd, &wr);
    GetClientRect(hwnd, &cr);
    int ncW = (wr.right - wr.left) - (cr.right - cr.left);
    int ncH = (wr.bottom - wr.top) - (cr.bottom - cr.top);
    int physW = MulDiv(logicalW, (int)dpi, 96) + ncW;
    int physH = MulDiv(logicalH, (int)dpi, 96) + ncH;
    SetWindowPos(hwnd, HWND_TOPMOST, 40, 40, physW, physH, SWP_SHOWWINDOW);
}

// ---- Win32 Input Injection ------------------------------------------------------------------

static void MoveMouseScreen(int sx, int sy)
{
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 1) vw = GetSystemMetrics(SM_CXSCREEN);
    if (vh <= 1) vh = GetSystemMetrics(SM_CYSCREEN);

    LONG nx = (LONG)std::llround(((double)(sx - vx) + 0.5) * 65535.0 / (double)vw);
    LONG ny = (LONG)std::llround(((double)(sy - vy) + 0.5) * 65535.0 / (double)vh);

    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dx = nx;
    in.mi.dy = ny;
    in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    SendInput(1, &in, sizeof(in));
}

static void MoveMouseLogical(const ClientGeom& g, int lx, int ly)
{
    int sx = g.screenX + (int)std::lround(lx * g.scaleX);
    int sy = g.screenY + (int)std::lround(ly * g.scaleY);
    MoveMouseScreen(sx, sy);
}

static void ClickAtCurrentPos()
{
    INPUT down{};
    down.type = INPUT_MOUSE;
    down.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    SendInput(1, &down, sizeof(down));
    SleepPreciseMs(2.0);
    INPUT up{};
    up.type = INPUT_MOUSE;
    up.mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(1, &up, sizeof(up));
}

static void ClickMouseLogical(const ClientGeom& g, int lx, int ly)
{
    MoveMouseLogical(g, lx, ly);
    SleepPreciseMs(4.0);
    ClickAtCurrentPos();
}

static void SendWheelDelta(int delta)
{
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_WHEEL;
    in.mi.mouseData = (DWORD)delta;
    SendInput(1, &in, sizeof(in));
}

static void SendKeyTap(WORD vk)
{
    WORD scan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    INPUT down{};
    down.type = INPUT_KEYBOARD;
    down.ki.wVk = vk;
    down.ki.wScan = scan;
    SendInput(1, &down, sizeof(down));
    SleepPreciseMs(2.0);
    INPUT up{};
    up.type = INPUT_KEYBOARD;
    up.ki.wVk = vk;
    up.ki.wScan = scan;
    up.ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &up, sizeof(up));
}

// ---- Windows Graphics Capture Engine --------------------------------------------------------

struct FrameSnapshot
{
    uint64_t seq = 0;
    int64_t sysRel100ns = 0;
    int64_t arrived100ns = 0;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> bgra; // tightly packed width * height * 4
};

struct FrameRecord
{
    uint64_t seq = 0;
    int64_t sysRel100ns = 0;
    int64_t arrived100ns = 0;
    int width = 0;
    int height = 0;
    bool roiChanged = false;
};

class WgcCapture
{
public:
    bool Init()
    {
        D3D_FEATURE_LEVEL fl{};
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
            &m_device, &fl, &m_context);
        if (FAILED(hr)) return false;

        ComPtr<IDXGIDevice> dxgi;
        hr = m_device.As(&dxgi);
        if (FAILED(hr)) return false;

        ComPtr<IInspectable> insp;
        hr = CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), &insp);
        if (FAILED(hr)) return false;
        hr = insp.As(&m_winrtDevice);
        return SUCCEEDED(hr);
    }

    bool Start(HWND hwnd)
    {
        Stop();
        m_hwnd = hwnd;

        ComPtr<IGraphicsCaptureItemInterop> interop;
        HRESULT hr = RoGetActivationFactory(
            HStringReference(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem).Get(),
            IID_PPV_ARGS(&interop));
        if (FAILED(hr)) { fprintf(stderr, "WGC: RoGetActivationFactory(Item) hr=0x%08lx\n", (unsigned long)hr); return false; }

        hr = interop->CreateForWindow(hwnd, IID_PPV_ARGS(&m_item));
        if (FAILED(hr)) { fprintf(stderr, "WGC: CreateForWindow(hwnd=%p) hr=0x%08lx\n", (void*)hwnd, (unsigned long)hr); return false; }

        ABI::Windows::Graphics::SizeInt32 sz{};
        hr = m_item->get_Size(&sz);
        if (FAILED(hr) || sz.Width <= 0 || sz.Height <= 0) { fprintf(stderr, "WGC: get_Size hr=0x%08lx sz=%dx%d\n", (unsigned long)hr, sz.Width, sz.Height); return false; }
        m_poolSize = sz;

        ComPtr<WGC::IDirect3D11CaptureFramePoolStatics2> poolStatics;
        hr = RoGetActivationFactory(
            HStringReference(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool).Get(),
            IID_PPV_ARGS(&poolStatics));
        if (FAILED(hr)) { fprintf(stderr, "WGC: RoGetActivationFactory(PoolStatics2) hr=0x%08lx\n", (unsigned long)hr); return false; }

        hr = poolStatics->CreateFreeThreaded(
            m_winrtDevice.Get(),
            WGD::DirectXPixelFormat_B8G8R8A8UIntNormalized,
            2,
            sz,
            &m_pool);
        if (FAILED(hr)) { fprintf(stderr, "WGC: CreateFreeThreaded hr=0x%08lx\n", (unsigned long)hr); return false; }

        auto cb = Callback<Microsoft::WRL::Implements<
            Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
            WF::ITypedEventHandler<WGC::Direct3D11CaptureFramePool*, IInspectable*>,
            Microsoft::WRL::FtmBase>>(
            [this](WGC::IDirect3D11CaptureFramePool* pool, IInspectable*) -> HRESULT {
                this->OnFrameArrived(pool);
                return S_OK;
            });
        hr = m_pool->add_FrameArrived(cb.Get(), &m_token);
        if (FAILED(hr)) { fprintf(stderr, "WGC: add_FrameArrived hr=0x%08lx\n", (unsigned long)hr); return false; }

        hr = m_pool->CreateCaptureSession(m_item.Get(), &m_session);
        if (FAILED(hr)) { fprintf(stderr, "WGC: CreateCaptureSession hr=0x%08lx\n", (unsigned long)hr); return false; }

        ComPtr<WGC::IGraphicsCaptureSession2> s2;
        if (SUCCEEDED(m_session.As(&s2))) s2->put_IsCursorCaptureEnabled(FALSE);

        ComPtr<WGC::IGraphicsCaptureSession3> s3;
        if (SUCCEEDED(m_session.As(&s3))) s3->put_IsBorderRequired(FALSE);

        // Unlock WGC capture rate above the 60 fps default (Windows 11 22H2+ / SDK 10.0.26100).
        // IGraphicsCaptureSession5::put_MinUpdateInterval({0}) delivers every DWM refresh (120 Hz).
        ComPtr<WGC::IGraphicsCaptureSession5> s5;
        if (SUCCEEDED(m_session.As(&s5)))
        {
            WF::TimeSpan zero{ 0 };
            s5->put_MinUpdateInterval(zero);
        }

        hr = m_session->StartCapture();
        if (FAILED(hr)) { fprintf(stderr, "WGC: StartCapture hr=0x%08lx\n", (unsigned long)hr); return false; }
        return true;
    }

    void Stop()
    {
        if (m_pool && m_token.value != 0)
        {
            m_pool->remove_FrameArrived(m_token);
            m_token.value = 0;
        }
        if (m_session)
        {
            ComPtr<WF::IClosable> c;
            if (SUCCEEDED(m_session.As(&c))) c->Close();
            m_session.Reset();
        }
        if (m_pool)
        {
            ComPtr<WF::IClosable> c;
            if (SUCCEEDED(m_pool.As(&c))) c->Close();
            m_pool.Reset();
        }
        m_item.Reset();
        std::lock_guard<std::mutex> lk(m_mutex);
        m_staging.Reset();
        m_stagingW = m_stagingH = 0;
        m_latest = FrameSnapshot{};
        m_recording = false;
        m_records.clear();
    }

    // Waits until a frame with seq > afterSeq arrives (up to timeoutMs). Returns true on arrival.
    bool WaitNextFrame(uint64_t afterSeq, double timeoutMs, FrameSnapshot& out)
    {
        std::unique_lock<std::mutex> lk(m_mutex);
        auto dur = std::chrono::microseconds((int64_t)(timeoutMs * 1000.0));
        bool ok = m_cv.wait_for(lk, dur, [&]() { return m_latest.seq > afterSeq; });
        if (!ok) return false;
        out = m_latest;
        return true;
    }

    FrameSnapshot Latest()
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        return m_latest;
    }

    uint64_t LatestSeq()
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        return m_latest.seq;
    }

    void StartRecording(int rx, int ry, int rw, int rh)
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_recRoi = { rx, ry, rw, rh };
        m_recPrevRoi.clear();
        if (m_latest.width > 0 && m_latest.height > 0 && rw > 0 && rh > 0)
        {
            ExtractRoiLocked(m_latest, m_recRoi, m_recPrevRoi);
        }
        m_records.clear();
        m_recording = true;
    }

    std::vector<FrameRecord> StopRecording()
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_recording = false;
        std::vector<FrameRecord> out;
        out.swap(m_records);
        return out;
    }

private:
    static void ExtractRoiLocked(const FrameSnapshot& f, const Roi& r, std::vector<uint8_t>& out)
    {
        int x0 = std::clamp(r.x, 0, f.width);
        int y0 = std::clamp(r.y, 0, f.height);
        int x1 = std::clamp(r.x + r.w, 0, f.width);
        int y1 = std::clamp(r.y + r.h, 0, f.height);
        int w = std::max(0, x1 - x0);
        int h = std::max(0, y1 - y0);
        out.resize((size_t)w * h * 4);
        for (int y = 0; y < h; y++)
        {
            memcpy(&out[(size_t)y * w * 4], &f.bgra[((size_t)(y0 + y) * f.width + x0) * 4], (size_t)w * 4);
        }
    }

    static bool RoiBuffersDiffer(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
    {
        if (a.size() != b.size()) return true;
        int diffPixels = 0;
        const size_t n = a.size();
        for (size_t i = 0; i < n; i += 4)
        {
            int db = std::abs((int)a[i] - (int)b[i]);
            int dg = std::abs((int)a[i + 1] - (int)b[i + 1]);
            int dr = std::abs((int)a[i + 2] - (int)b[i + 2]);
            if (db > 8 || dg > 8 || dr > 8)
            {
                if (++diffPixels >= 4) return true;
            }
        }
        return false;
    }

    void OnFrameArrived(WGC::IDirect3D11CaptureFramePool* pool)
    {
        ComPtr<WGC::IDirect3D11CaptureFrame> frame;
        if (FAILED(pool->TryGetNextFrame(&frame)) || !frame) return;

        const int64_t arrived = Now100ns();
        WF::TimeSpan ts{};
        frame->get_SystemRelativeTime(&ts);
        ABI::Windows::Graphics::SizeInt32 contentSize{};
        frame->get_ContentSize(&contentSize);

        ComPtr<WGD3D::IDirect3DSurface> surf;
        if (FAILED(frame->get_Surface(&surf)) || !surf) return;

        ComPtr<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess> access;
        if (FAILED(surf.As(&access))) return;

        ComPtr<ID3D11Texture2D> tex;
        if (FAILED(access->GetInterface(IID_PPV_ARGS(&tex))) || !tex) return;

        D3D11_TEXTURE2D_DESC desc{};
        tex->GetDesc(&desc);

        // Grow the pool when the window outgrows it. Recreating it on every size change drops
        // frames from apps that present a single frame per resize.
        if (contentSize.Width > 0 && contentSize.Height > 0 &&
            (contentSize.Width > m_poolSize.Width || contentSize.Height > m_poolSize.Height))
        {
            m_poolSize = { std::max(m_poolSize.Width, contentSize.Width), std::max(m_poolSize.Height, contentSize.Height) };
            pool->Recreate(m_winrtDevice.Get(), WGD::DirectXPixelFormat_B8G8R8A8UIntNormalized, 2, m_poolSize);
        }

        const int w = std::min((int)desc.Width, std::max(1, (int)contentSize.Width));
        const int h = std::min((int)desc.Height, std::max(1, (int)contentSize.Height));

        std::lock_guard<std::mutex> lk(m_mutex);
        if (!m_staging || m_stagingW != (int)desc.Width || m_stagingH != (int)desc.Height)
        {
            m_staging.Reset();
            D3D11_TEXTURE2D_DESC sd = desc;
            sd.Usage = D3D11_USAGE_STAGING;
            sd.BindFlags = 0;
            sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            sd.MiscFlags = 0;
            if (FAILED(m_device->CreateTexture2D(&sd, nullptr, &m_staging))) return;
            m_stagingW = (int)desc.Width;
            m_stagingH = (int)desc.Height;
        }

        m_context->CopyResource(m_staging.Get(), tex.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_context->Map(m_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return;

        m_latest.seq++;
        m_latest.sysRel100ns = ts.Duration;
        m_latest.arrived100ns = arrived;
        m_latest.width = w;
        m_latest.height = h;
        m_latest.bgra.resize((size_t)w * h * 4);
        for (int y = 0; y < h; y++)
        {
            memcpy(&m_latest.bgra[(size_t)y * w * 4], (const uint8_t*)mapped.pData + (size_t)y * mapped.RowPitch, (size_t)w * 4);
        }
        m_context->Unmap(m_staging.Get(), 0);

        if (m_recording)
        {
            FrameRecord rec{};
            rec.seq = m_latest.seq;
            rec.sysRel100ns = m_latest.sysRel100ns;
            rec.arrived100ns = m_latest.arrived100ns;
            rec.width = w;
            rec.height = h;
            if (m_recRoi.w > 0 && m_recRoi.h > 0)
            {
                std::vector<uint8_t> cur;
                ExtractRoiLocked(m_latest, m_recRoi, cur);
                rec.roiChanged = m_recPrevRoi.empty() || RoiBuffersDiffer(m_recPrevRoi, cur);
                if (rec.roiChanged) m_recPrevRoi.swap(cur);
            }
            else
            {
                rec.roiChanged = true;
            }
            m_records.push_back(rec);
        }

        m_cv.notify_all();
    }

    ComPtr<ID3D11Device> m_device;
    ComPtr<ID3D11DeviceContext> m_context;
    ComPtr<WGD3D::IDirect3DDevice> m_winrtDevice;
    ComPtr<WGC::IGraphicsCaptureItem> m_item;
    ComPtr<WGC::IDirect3D11CaptureFramePool> m_pool;
    ComPtr<WGC::IGraphicsCaptureSession> m_session;
    EventRegistrationToken m_token{};
    ABI::Windows::Graphics::SizeInt32 m_poolSize{};
    HWND m_hwnd = nullptr;

    std::mutex m_mutex;
    std::condition_variable m_cv;
    ComPtr<ID3D11Texture2D> m_staging;
    int m_stagingW = 0, m_stagingH = 0;
    FrameSnapshot m_latest;

    bool m_recording = false;
    Roi m_recRoi{};
    std::vector<uint8_t> m_recPrevRoi;
    std::vector<FrameRecord> m_records;
};

// ---- Pixel helpers --------------------------------------------------------------------------

static uint32_t SamplePixelRgb(const FrameSnapshot& f, int px, int py)
{
    if (px < 0 || py < 0 || px >= f.width || py >= f.height) return 0;
    size_t idx = ((size_t)py * f.width + px) * 4;
    uint32_t b = f.bgra[idx];
    uint32_t g = f.bgra[idx + 1];
    uint32_t r = f.bgra[idx + 2];
    return (r << 16) | (g << 8) | b;
}

static int MaxRgbDiff(uint32_t a, uint32_t b)
{
    int dr = std::abs((int)((a >> 16) & 0xff) - (int)((b >> 16) & 0xff));
    int dg = std::abs((int)((a >> 8) & 0xff) - (int)((b >> 8) & 0xff));
    int db = std::abs((int)(a & 0xff) - (int)(b & 0xff));
    return std::max({ dr, dg, db });
}

static Roi LogicalToFrameRoi(const ClientGeom& g, Roi lr)
{
    return {
        g.cropX + (int)std::lround(lr.x * g.scaleX),
        g.cropY + (int)std::lround(lr.y * g.scaleY),
        std::max(1, (int)std::lround(lr.w * g.scaleX)),
        std::max(1, (int)std::lround(lr.h * g.scaleY)),
    };
}

static bool RoiChanged(const FrameSnapshot& a, const FrameSnapshot& b, const Roi& r, int minPixels = 6)
{
    if (a.width != b.width || a.height != b.height) return true;
    int x0 = std::clamp(r.x, 0, a.width);
    int y0 = std::clamp(r.y, 0, a.height);
    int x1 = std::clamp(r.x + r.w, 0, a.width);
    int y1 = std::clamp(r.y + r.h, 0, a.height);
    int changed = 0;
    for (int y = y0; y < y1; y++)
    {
        const uint8_t* pa = &a.bgra[((size_t)y * a.width + x0) * 4];
        const uint8_t* pb = &b.bgra[((size_t)y * b.width + x0) * 4];
        for (int x = x0; x < x1; x++)
        {
            if (std::abs((int)pa[0] - (int)pb[0]) > 10 ||
                std::abs((int)pa[1] - (int)pb[1]) > 10 ||
                std::abs((int)pa[2] - (int)pb[2]) > 10)
            {
                if (++changed >= minPixels) return true;
            }
            pa += 4;
            pb += 4;
        }
    }
    return false;
}

// True when a frame shows the same pixels as a reference of the same size, sampled along rows
// and columns that cross the whole window, including the right and bottom edges a resize exposes.
// A small share of differing samples is allowed for antialiasing and subpixel text.
static bool FramesMatch(const FrameSnapshot& f, const FrameSnapshot& ref)
{
    if (f.width != ref.width || f.height != ref.height || f.width < 16 || f.height < 16) return false;
    int samples = 0, differing = 0;
    auto check = [&](int x, int y) {
        samples++;
        if (MaxRgbDiff(SamplePixelRgb(f, x, y), SamplePixelRgb(ref, x, y)) > 8) differing++;
    };
    for (double fy : { 0.08, 0.25, 0.5, 0.75, 0.92 })
    {
        const int y = (int)(f.height * fy);
        for (int x = 0; x < f.width; x += 2) check(x, y);
    }
    for (int x = 0; x < f.width; x += 2) check(x, f.height - 6);
    for (int y = 0; y < f.height; y += 2)
    {
        check(f.width / 2, y);
        check(f.width - 6, y);
    }
    return differing * 400 <= samples;
}

static int CountLayoutMatches(const FrameSnapshot& f, const ClientGeom& g, bool isList, std::string* mismatchLog = nullptr)
{
    const CheckPt* pts = isList ? kListChecks : kAppChecks;
    const int n = isList ? (int)(sizeof(kListChecks) / sizeof(kListChecks[0]))
                         : (int)(sizeof(kAppChecks) / sizeof(kAppChecks[0]));
    int passed = 0;
    for (int i = 0; i < n; i++)
    {
        int px = g.cropX + (int)std::lround(pts[i].x * g.scaleX);
        int py = g.cropY + (int)std::lround(pts[i].y * g.scaleY);
        uint32_t got = SamplePixelRgb(f, px, py);
        if (MaxRgbDiff(got, pts[i].rgb) <= 16)
        {
            passed++;
        }
        else if (mismatchLog)
        {
            char buf[128];
            snprintf(buf, sizeof(buf), "%s(%d,%d):got=#%06x,exp=#%06x; ", pts[i].name, pts[i].x, pts[i].y, got, pts[i].rgb);
            *mismatchLog += buf;
        }
    }
    return passed;
}

static void SaveBmpClient(const FrameSnapshot& f, const ClientGeom& g, const std::string& path)
{
    int x0 = std::clamp(g.cropX, 0, f.width);
    int y0 = std::clamp(g.cropY, 0, f.height);
    int w = std::min(g.clientW, f.width - x0);
    int h = std::min(g.clientH, f.height - y0);
    if (w <= 0 || h <= 0) return;

    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    ih.biSize = sizeof(ih);
    ih.biWidth = w;
    ih.biHeight = -h; // top-down
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    ih.biCompression = BI_RGB;
    uint32_t imgSize = (uint32_t)w * (uint32_t)h * 4;
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = fh.bfOffBits + imgSize;

    std::ofstream out(path, std::ios::binary);
    if (!out) return;
    out.write((const char*)&fh, sizeof(fh));
    out.write((const char*)&ih, sizeof(ih));
    for (int y = 0; y < h; y++)
    {
        out.write((const char*)&f.bgra[((size_t)(y0 + y) * f.width + x0) * 4], (size_t)w * 4);
    }
}

// ---- Process launch helper ------------------------------------------------------------------

struct LaunchedApp
{
    PROCESS_INFORMATION pi{};
    HWND hwnd = nullptr;
    int64_t launch100ns = 0;

    void Kill()
    {
        if (pi.hProcess)
        {
            TerminateProcess(pi.hProcess, 0);
            WaitForSingleObject(pi.hProcess, 3000);
            CloseHandle(pi.hProcess);
            pi.hProcess = nullptr;
        }
        if (pi.hThread)
        {
            CloseHandle(pi.hThread);
            pi.hThread = nullptr;
        }
        hwnd = nullptr;
    }
};

static bool LaunchApp(const std::wstring& exe, const std::wstring& args, LaunchedApp& out)
{
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    out.launch100ns = Now100ns();
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &out.pi))
    {
        return false;
    }
    out.hwnd = WaitForWindow(out.pi.dwProcessId, out.pi.hProcess, 15000.0);
    if (!out.hwnd)
    {
        out.Kill();
        return false;
    }
    return true;
}

// ---- Probe runner helpers -------------------------------------------------------------------

struct ProbeResult
{
    std::string name;
    bool ok = false;
    int samples = 0;
    int timeouts = 0;
    double p50Ms = 0.0;
    double p95Ms = 0.0;
    double cpuMs = 0.0;
};

static bool WaitRoiChange(WgcCapture& cap, const FrameSnapshot& baseline, const Roi& roi,
    int64_t inputTs100ns, double timeoutMs, double& outLatencyMs, FrameSnapshot& outFrame, int minPixels = 6)
{
    const double deadline = NowMs() + timeoutMs;
    uint64_t seq = baseline.seq;
    while (NowMs() < deadline)
    {
        double rem = deadline - NowMs();
        if (rem <= 0.0) break;
        FrameSnapshot f;
        if (!cap.WaitNextFrame(seq, std::min(rem, 100.0), f)) continue;
        seq = f.seq;
        if (RoiChanged(baseline, f, roi, minPixels))
        {
            // Prefer SystemRelativeTime if it is in the same epoch as QPC (>= inputTs100ns - 5ms),
            // otherwise fall back to arrived100ns.
            int64_t ts = f.sysRel100ns;
            if (ts < inputTs100ns - 500000 || ts > f.arrived100ns + 500000) ts = f.arrived100ns;
            outLatencyMs = std::max(0.0, (double)(ts - inputTs100ns) / 10000.0);
            outFrame = std::move(f);
            return true;
        }
    }
    return false;
}

static void WaitSettle(WgcCapture& cap, double quietMs = 60.0, double maxWaitMs = 500.0)
{
    const double end = NowMs() + maxWaitMs;
    uint64_t seq = cap.LatestSeq();
    while (NowMs() < end)
    {
        FrameSnapshot f;
        if (!cap.WaitNextFrame(seq, quietMs, f)) return;
        seq = f.seq;
    }
}

// Runs a symmetric or asymmetric probe: `doAction` triggers forward, `undoAction` restores.
template <typename FwdFn, typename UndoFn>
static ProbeResult RunInteractionProbe(
    const char* name,
    WgcCapture& cap,
    HANDLE proc,
    const Roi& frameRoi,
    int numSamples,
    double refreshPeriodMs,
    std::mt19937& rng,
    FwdFn doAction,
    UndoFn undoAction,
    ProbeResult* reverseOut = nullptr,
    int minPixels = 6)
{
    ProbeResult res{};
    res.name = name;
    ProbeResult rev{};
    if (reverseOut) rev.name = reverseOut->name;

    std::uniform_real_distribution<double> jitter(0.0, refreshPeriodMs);
    std::vector<double> fwdLat, revLat;

    // Warm up 1 cycle so caches / focus are settled
    {
        FrameSnapshot base = cap.Latest();
        doAction();
        double tmp = 0;
        FrameSnapshot f;
        WaitRoiChange(cap, base, frameRoi, Now100ns(), 2000.0, tmp, f, minPixels);
        WaitSettle(cap, 40.0, 250.0);
        base = cap.Latest();
        undoAction();
        WaitRoiChange(cap, base, frameRoi, Now100ns(), 2000.0, tmp, f, minPixels);
        WaitSettle(cap, 40.0, 250.0);
    }

    double fwdCpuSum = 0.0;
    double revCpuSum = 0.0;

    for (int i = 0; i < numSamples; i++)
    {
        // Random sub-refresh phase offset (prevents vblank phase-locking)
        double jms = jitter(rng);
        SleepPreciseMs(jms);

        FrameSnapshot base = cap.Latest();
        ProcessCpuSample c0 = SampleProcessCpu(proc);
        int64_t tIn = Now100ns();
        doAction();
        double lat = 0.0;
        FrameSnapshot changed;
        bool hit = WaitRoiChange(cap, base, frameRoi, tIn, 2500.0, lat, changed, minPixels);
        ProcessCpuSample c1 = SampleProcessCpu(proc);
        // Let any trailing transition frame settle before the reverse action
        WaitSettle(cap, 20.0, 80.0);

        if (hit)
        {
            fwdLat.push_back(lat);
            fwdCpuSum += CpuMsBetween(c0, c1);
        }
        else
        {
            res.timeouts++;
        }

        // Undo / reverse direction
        double jms2 = jitter(rng);
        SleepPreciseMs(jms2);

        FrameSnapshot base2 = cap.Latest();
        ProcessCpuSample rc0 = SampleProcessCpu(proc);
        int64_t tIn2 = Now100ns();
        undoAction();
        double lat2 = 0.0;
        FrameSnapshot changed2;
        bool hit2 = WaitRoiChange(cap, base2, frameRoi, tIn2, 2500.0, lat2, changed2, minPixels);
        ProcessCpuSample rc1 = SampleProcessCpu(proc);
        WaitSettle(cap, 20.0, 80.0);

        if (reverseOut)
        {
            if (hit2)
            {
                revLat.push_back(lat2);
                revCpuSum += CpuMsBetween(rc0, rc1);
            }
            else
            {
                rev.timeouts++;
            }
        }

        // Bail early if clearly over budget (> 1200 ms)
        if ((hit && lat > 1200.0) || (!hit && res.timeouts >= 2)) break;
    }

    res.samples = (int)fwdLat.size();
    if (!fwdLat.empty())
    {
        res.ok = true;
        res.p50Ms = Percentile(fwdLat, 0.50);
        res.p95Ms = Percentile(fwdLat, 0.95);
        res.cpuMs = fwdCpuSum / (double)fwdLat.size();
    }
    if (reverseOut)
    {
        rev.samples = (int)revLat.size();
        if (!revLat.empty())
        {
            rev.ok = true;
            rev.p50Ms = Percentile(revLat, 0.50);
            rev.p95Ms = Percentile(revLat, 0.95);
            rev.cpuMs = revCpuSum / (double)revLat.size();
        }
        *reverseOut = rev;
    }
    return res;
}

struct PacingResult
{
    std::string name;
    bool ok = false;
    int changedFrames = 0;
    int totalFrames = 0;
    double durationS = 0.0;
    double fps = 0.0;
    double missedPct = 0.0;
    double cpuMsPerFrame = 0.0;
};

static std::wstring ToWide(const char* s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), n);
    return w;
}

static std::string JsonEscape(const std::string& s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s)
    {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out.push_back(c);
    }
    return out;
}

// ---- Main -----------------------------------------------------------------------------------

int main(int argc, char** argv)
{
    timeBeginPeriod(1);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    RoInitialize(RO_INIT_MULTITHREADED);

    std::string framework = "unknown";
    std::string exePath;
    std::string scenario = "app";
    int rows = 30;
    int samples = 10;
    int startupRuns = 3;
    std::string outPath;
    std::string bmpPath;

    for (int i = 1; i < argc; i++)
    {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return (i + 1 < argc) ? std::string(argv[++i]) : ""; };
        if (a == "--framework") framework = next();
        else if (a == "--exe") exePath = next();
        else if (a == "--scenario") scenario = next();
        else if (a == "--rows") rows = atoi(next().c_str());
        else if (a == "--samples") samples = atoi(next().c_str());
        else if (a == "--startup-runs") startupRuns = atoi(next().c_str());
        else if (a == "--out") outPath = next();
        else if (a == "--bmp") bmpPath = next();
    }

    if (exePath.empty())
    {
        fprintf(stderr, "usage: win_bench --framework NAME --exe PATH --scenario app|list --rows N [--samples 10] [--out FILE] [--bmp FILE]\n");
        return 2;
    }

    const bool isList = (scenario == "list");
    const double displayHz = QueryDisplayHz();
    const double refreshPeriodMs = 1000.0 / displayHz;
    const std::wstring wExe = ToWide(exePath.c_str());
    const std::wstring wArgs = L"--scenario " + ToWide(scenario.c_str()) + L" --rows " + std::to_wstring(rows);

    POINT savedCursor{};
    GetCursorPos(&savedCursor);

    WgcCapture cap;
    if (!cap.Init())
    {
        fprintf(stderr, "Failed to initialize D3D11/WGC\n");
        return 2;
    }

    // ---- 1. Startup (startupRuns launches) ----
    std::vector<double> startupSamples;
    int layoutMatched = 0;
    int layoutTotal = isList ? 4 : 9;
    std::string layoutMismatches;
    LaunchedApp app{};
    ClientGeom geom{};

    for (int r = 0; r < std::max(1, startupRuns); r++)
    {
        if (app.pi.hProcess)
        {
            cap.Stop();
            app.Kill();
            Sleep(150);
        }

        if (!LaunchApp(wExe, wArgs, app))
        {
            fprintf(stderr, "Failed to launch %s\n", exePath.c_str());
            return 1;
        }
        BringWindowToFront(app.hwnd);
        if (!cap.Start(app.hwnd))
        {
            app.Kill();
            fprintf(stderr, "Failed to start WGC on %s\n", exePath.c_str());
            return 1;
        }

        const double deadline = NowMs() + 12000.0;
        uint64_t seq = 0;
        double readyMs = -1.0;
        int bestMatch = -1;
        FrameSnapshot readyFrame;

        while (NowMs() < deadline)
        {
            FrameSnapshot f;
            if (!cap.WaitNextFrame(seq, 100.0, f)) continue;
            seq = f.seq;
            geom = ReadClientGeom(app.hwnd);
            int m = CountLayoutMatches(f, geom, isList);
            if (m > bestMatch)
            {
                bestMatch = m;
                readyFrame = f;
            }
            // Ready once all layout checks pass (or at least 7/9 for app / 3/4 for list on minor border diffs)
            if (m >= layoutTotal - 1)
            {
                int64_t ts = f.sysRel100ns;
                if (ts < app.launch100ns || ts > f.arrived100ns + 500000) ts = f.arrived100ns;
                readyMs = (double)(ts - app.launch100ns) / 10000.0;
                readyFrame = f;
                bestMatch = m;
                break;
            }
        }
        if (readyMs < 0.0 && readyFrame.seq > 0)
        {
            int64_t ts = readyFrame.sysRel100ns;
            if (ts < app.launch100ns || ts > readyFrame.arrived100ns + 500000) ts = readyFrame.arrived100ns;
            readyMs = (double)(ts - app.launch100ns) / 10000.0;
        }
        if (readyMs > 0.0) startupSamples.push_back(readyMs);

        if (r == std::max(1, startupRuns) - 1)
        {
            // Keep this final instance running for all subsequent probes!
            Sleep(250);
            geom = ReadClientGeom(app.hwnd);
            MoveMouseLogical(geom, 500, 32); // park pointer in empty topbar
            WaitSettle(cap, 80.0, 400.0);
            FrameSnapshot latest = cap.Latest();
            layoutMismatches.clear();
            layoutMatched = CountLayoutMatches(latest, geom, isList, &layoutMismatches);
            if (!bmpPath.empty() && latest.seq > 0)
            {
                SaveBmpClient(latest, geom, bmpPath);
            }
        }
    }

    const double startupMs = Percentile(startupSamples, 0.50);

    // ---- 2. Idle (2.5 s) ----
    WaitSettle(cap, 100.0, 500.0);
    cap.StartRecording(0, 0, 0, 0);
    ProcessCpuSample idleC0 = SampleProcessCpu(app.pi.hProcess);
    Sleep(2500);
    ProcessCpuSample idleC1 = SampleProcessCpu(app.pi.hProcess);
    auto idleFrames = cap.StopRecording();
    const double idleWallS = std::max(0.001, idleC1.wallS - idleC0.wallS);
    const double idleCpuMsPerS = CpuMsBetween(idleC0, idleC1) / idleWallS;
    const double idleFps = (double)idleFrames.size() / idleWallS;
    const MemStats mem = SampleMemory(app.pi.hProcess);

    // ---- 3. Interactive Probes ----
    std::mt19937 rng(0xC0FFEE + (uint32_t)rows);
    std::vector<ProbeResult> probes;
    std::vector<PacingResult> pacing;

    // Ensure foreground before interactive probes (click empty topbar to activate)
    BringWindowToFront(app.hwnd);
    geom = ReadClientGeom(app.hwnd);
    ClickMouseLogical(geom, 500, 32);
    Sleep(50);
    WaitSettle(cap, 40.0, 200.0);

    if (!isList)
    {
        // hover-nav: nav 3 (Products) vs nav 5 (Reports)
        {
            Roi r = LogicalToFrameRoi(geom, { 12, 212, 216, 40 });
            MoveMouseLogical(geom, 120, 300);
            WaitSettle(cap, 40.0, 200.0);
            probes.push_back(RunInteractionProbe("hover_nav", cap, app.pi.hProcess, r, samples, refreshPeriodMs, rng,
                [&]() { MoveMouseLogical(geom, 120, 232); },
                [&]() { MoveMouseLogical(geom, 120, 300); }));
        }

        // hover-row: order row 1 vs order row 3
        {
            Roi r = LogicalToFrameRoi(geom, { 264, 648, 992, 52 });
            MoveMouseLogical(geom, 760, 778);
            WaitSettle(cap, 40.0, 200.0);
            probes.push_back(RunInteractionProbe("hover_row", cap, app.pi.hProcess, r, samples, refreshPeriodMs, rng,
                [&]() { MoveMouseLogical(geom, 760, 674); },
                [&]() { MoveMouseLogical(geom, 760, 778); }));
        }

        bool overBudget = !probes.empty() && probes.back().ok && probes.back().p50Ms > 500.0;

        if (!overBudget)
        {
            // click-compare: toggle switch (1216, 426), ROI chart plot (284, 288, 600, 228)
            {
                Roi r = LogicalToFrameRoi(geom, { 284, 288, 600, 228 });
                MoveMouseLogical(geom, 1216, 426);
                WaitSettle(cap, 40.0, 200.0);
                probes.push_back(RunInteractionProbe("click_compare", cap, app.pi.hProcess, r, samples, refreshPeriodMs, rng,
                    [&]() { ClickAtCurrentPos(); },
                    [&]() { ClickAtCurrentPos(); }));
            }

            // click-filter: toggle Refunded checkbox (949, 384), ROI orders from row 1
            {
                Roi r = LogicalToFrameRoi(geom, { 264, 648, 992, 152 });
                MoveMouseLogical(geom, 949, 384);
                WaitSettle(cap, 40.0, 200.0);
                probes.push_back(RunInteractionProbe("click_filter", cap, app.pi.hProcess, r, samples, refreshPeriodMs, rng,
                    [&]() { ClickAtCurrentPos(); },
                    [&]() { ClickAtCurrentPos(); }));
            }

            // click-sort: click AMOUNT header (1202, 574), ROI orders from row 0
            {
                Roi r = LogicalToFrameRoi(geom, { 264, 596, 992, 204 });
                MoveMouseLogical(geom, 1202, 574);
                WaitSettle(cap, 40.0, 200.0);
                probes.push_back(RunInteractionProbe("click_sort", cap, app.pi.hProcess, r, samples, refreshPeriodMs, rng,
                    [&]() { ClickAtCurrentPos(); },
                    [&]() { ClickAtCurrentPos(); }));
            }

            // click-menu: click Export button (1148, 32), ROI (1100, 54, 160, 126)
            {
                Roi r = LogicalToFrameRoi(geom, { 1100, 54, 160, 126 });
                MoveMouseLogical(geom, 1148, 32);
                WaitSettle(cap, 40.0, 200.0);
                probes.push_back(RunInteractionProbe("click_menu", cap, app.pi.hProcess, r, samples, refreshPeriodMs, rng,
                    [&]() { ClickAtCurrentPos(); },
                    [&]() { ClickAtCurrentPos(); }));
            }

            // key-search (split: hide all with 'z', restore all with Backspace)
            {
                // Ensure any previous menu/popover is dismissed (and done animating) before
                // focusing search. This is untimed setup, so every app gets to settle.
                SendKeyTap(VK_ESCAPE);
                WaitSettle(cap, 60.0, 400.0);
                ClickMouseLogical(geom, 500, 32);
                WaitSettle(cap, 60.0, 400.0);
                MoveMouseLogical(geom, 816, 32);
                SleepPreciseMs(25.0);
                // Hold focus click across >1 frame so press-triggered focus always latches
                {
                    INPUT down{}; down.type = INPUT_MOUSE; down.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
                    SendInput(1, &down, sizeof(down));
                    SleepPreciseMs(25.0);
                    INPUT up{}; up.type = INPUT_MOUSE; up.mi.dwFlags = MOUSEEVENTF_LEFTUP;
                    SendInput(1, &up, sizeof(up));
                }
                WaitSettle(cap, 60.0, 250.0);
                Roi r = LogicalToFrameRoi(geom, { 264, 596, 992, 204 });
                ProbeResult restore{};
                restore.name = "key_search_restore";
                ProbeResult hide = RunInteractionProbe("key_search_hide", cap, app.pi.hProcess, r, std::min(samples, 8), refreshPeriodMs, rng,
                    [&]() { SendKeyTap('Z'); },
                    [&]() { SendKeyTap(VK_BACK); },
                    &restore);
                probes.push_back(hide);
                probes.push_back(restore);
                // Defocus search
                ClickMouseLogical(geom, 500, 32);
                WaitSettle(cap, 40.0, 200.0);
            }

            // page-messages / page-overview (split directions)
            {
                Roi r = LogicalToFrameRoi(geom, { 240, 64, 1040, 736 });
                ProbeResult toOverview{};
                toOverview.name = "page_overview";
                ProbeResult toMessages = RunInteractionProbe("page_messages", cap, app.pi.hProcess, r, std::min(samples, 6), refreshPeriodMs, rng,
                    [&]() { ClickMouseLogical(geom, 120, 364); },
                    [&]() { ClickMouseLogical(geom, 120, 100); },
                    &toOverview);
                probes.push_back(toMessages);
                probes.push_back(toOverview);
            }

            // scroll glide (1.5 s continuous wheel input over orders)
            {
                MoveMouseLogical(geom, 760, 720);
                WaitSettle(cap, 40.0, 200.0);
                Roi sr = LogicalToFrameRoi(geom, { 264, 88, 992, 552 });
                cap.StartRecording(sr.x, sr.y, sr.w, sr.h);
                ProcessCpuSample sc0 = SampleProcessCpu(app.pi.hProcess);
                const double durMs = 1500.0;
                const double tStart = NowMs();
                int step = 0;
                while (NowMs() - tStart < durMs)
                {
                    // Reverse direction periodically on small row counts so we never hit scroll ends
                    double elapsed = NowMs() - tStart;
                    int dir = (rows <= 50)
                        ? (((int)(elapsed / 375.0) % 2 == 0) ? -1 : 1)
                        : ((elapsed < durMs * 0.5) ? -1 : 1);
                    SendWheelDelta(dir * (rows <= 50 ? 24 : 40));
                    step++;
                    double target = tStart + step * refreshPeriodMs;
                    SleepPreciseMs(target - NowMs());
                }
                ProcessCpuSample sc1 = SampleProcessCpu(app.pi.hProcess);
                auto recs = cap.StopRecording();

                PacingResult pr{};
                pr.name = "scroll";
                pr.durationS = std::max(0.001, sc1.wallS - sc0.wallS);
                pr.totalFrames = (int)recs.size();
                for (const auto& rec : recs)
                {
                    if (rec.roiChanged) pr.changedFrames++;
                }
                pr.fps = (double)pr.changedFrames / pr.durationS;
                double expected = displayHz * pr.durationS;
                pr.missedPct = std::clamp(100.0 * (1.0 - (double)pr.changedFrames / std::max(1.0, expected)), 0.0, 100.0);
                pr.cpuMsPerFrame = pr.changedFrames > 0 ? CpuMsBetween(sc0, sc1) / (double)pr.changedFrames : 0.0;
                pr.ok = pr.changedFrames > 0;
                pacing.push_back(pr);
            }

            // live (2.0 s with live toggle ON: spinner + 10 Hz KPIs)
            {
                Roi lr = LogicalToFrameRoi(geom, { 264, 0, 820, 200 });
                ClickMouseLogical(geom, 996, 32); // live ON
                Sleep(150);
                cap.StartRecording(lr.x, lr.y, lr.w, lr.h);
                ProcessCpuSample lc0 = SampleProcessCpu(app.pi.hProcess);
                Sleep(1800);
                ProcessCpuSample lc1 = SampleProcessCpu(app.pi.hProcess);
                auto recs = cap.StopRecording();
                ClickMouseLogical(geom, 996, 32); // live OFF
                WaitSettle(cap, 60.0, 300.0);

                PacingResult pr{};
                pr.name = "live";
                pr.durationS = std::max(0.001, lc1.wallS - lc0.wallS);
                pr.totalFrames = (int)recs.size();
                for (const auto& rec : recs)
                {
                    if (rec.roiChanged) pr.changedFrames++;
                }
                pr.fps = (double)pr.changedFrames / pr.durationS;
                double expected = displayHz * pr.durationS;
                pr.missedPct = std::clamp(100.0 * (1.0 - (double)pr.changedFrames / std::max(1.0, expected)), 0.0, 100.0);
                pr.cpuMsPerFrame = pr.changedFrames > 0 ? CpuMsBetween(lc0, lc1) / (double)pr.changedFrames : 0.0;
                pr.ok = pr.changedFrames > 0;
                pacing.push_back(pr);
            }

            // resize: 10 steps from 640x480 to 1200x800 logical px. A step counts as done when a
            // captured frame matches a reference that was allowed to settle at that same size,
            // so a frame that only shows the new window size with unpainted edges doesn't count.
            {
                ProbeResult rz{};
                rz.name = "resize";
                ProbeResult rzFirst{};
                rzFirst.name = "resize_first";
                std::vector<double> rzLat, rzFirstLat;
                double rzCpu = 0.0;
                const int steps = 10;
                auto stepSize = [&](int s) { return std::pair<int, int>{ 640 + (1200 - 640) * s / steps, 480 + (800 - 480) * s / steps }; };

                // Keep the pointer off the window so hover states can't differ between passes.
                MoveMouseScreen(5, 5);
                std::vector<FrameSnapshot> refs(steps + 1);
                for (int s = 0; s <= steps; s++)
                {
                    const auto [w, h] = stepSize(s);
                    SetClientSizeLogical(app.hwnd, w, h);
                    Sleep(300);
                    WaitSettle(cap, 80.0, 600.0);
                    refs[s] = cap.Latest();
                }

                SetClientSizeLogical(app.hwnd, 640, 480);
                Sleep(150);
                WaitSettle(cap, 40.0, 300.0);
                for (int s = 1; s <= steps; s++)
                {
                    const auto [w, h] = stepSize(s);
                    SleepPreciseMs(std::uniform_real_distribution<double>(0.0, refreshPeriodMs)(rng));
                    FrameSnapshot base = cap.Latest();
                    ProcessCpuSample c0 = SampleProcessCpu(app.pi.hProcess);
                    int64_t tIn = Now100ns();
                    SetClientSizeLogical(app.hwnd, w, h);

                    const FrameSnapshot& ref = refs[s];
                    const double deadline = NowMs() + 2500.0;
                    uint64_t seq = base.seq;
                    bool sized = false, painted = false;
                    while (NowMs() < deadline)
                    {
                        FrameSnapshot f;
                        if (!cap.WaitNextFrame(seq, 100.0, f)) continue;
                        seq = f.seq;
                        if (f.width != ref.width || f.height != ref.height) continue;
                        int64_t ts = f.sysRel100ns;
                        if (ts < tIn - 500000 || ts > f.arrived100ns + 500000) ts = f.arrived100ns;
                        const double ms = std::max(0.0, (double)(ts - tIn) / 10000.0);
                        if (!sized)
                        {
                            rzFirstLat.push_back(ms);
                            sized = true;
                        }
                        if (FramesMatch(f, ref))
                        {
                            rzLat.push_back(ms);
                            rzCpu += CpuMsBetween(c0, SampleProcessCpu(app.pi.hProcess));
                            painted = true;
                            break;
                        }
                    }
                    if (!sized) rzFirst.timeouts++;
                    if (!painted) rz.timeouts++;
                    WaitSettle(cap, 25.0, 100.0);
                }
                SetClientSizeLogical(app.hwnd, 1280, 800);
                for (ProbeResult* r : { &rz, &rzFirst })
                {
                    const std::vector<double>& lat = r == &rz ? rzLat : rzFirstLat;
                    r->samples = (int)lat.size();
                    if (lat.empty()) continue;
                    r->ok = true;
                    r->p50Ms = Percentile(lat, 0.50);
                    r->p95Ms = Percentile(lat, 0.95);
                }
                if (!rzLat.empty()) rz.cpuMs = rzCpu / (double)rzLat.size();
                probes.push_back(rz);
                probes.push_back(rzFirst);
            }
        }
    }
    else
    {
        // ---- List scenario probes ----
        // hover-row: row 1 (y=122) vs row 3 (y=226)
        {
            Roi r = LogicalToFrameRoi(geom, { 0, 96, 1280, 52 });
            MoveMouseLogical(geom, 760, 226);
            WaitSettle(cap, 40.0, 200.0);
            probes.push_back(RunInteractionProbe("hover_row", cap, app.pi.hProcess, r, samples, refreshPeriodMs, rng,
                [&]() { MoveMouseLogical(geom, 760, 122); },
                [&]() { MoveMouseLogical(geom, 760, 226); }));
        }

        // click-sort: AMOUNT header at (1226, 22)
        {
            Roi r = LogicalToFrameRoi(geom, { 0, 44, 1280, 756 });
            MoveMouseLogical(geom, 1226, 22);
            WaitSettle(cap, 40.0, 200.0);
            probes.push_back(RunInteractionProbe("click_sort", cap, app.pi.hProcess, r, std::min(samples, 6), refreshPeriodMs, rng,
                [&]() { ClickAtCurrentPos(); },
                [&]() { ClickAtCurrentPos(); }));
        }

        // scroll glide (1.5 s continuous wheel input over list)
        {
            MoveMouseLogical(geom, 760, 720);
            WaitSettle(cap, 40.0, 200.0);
            Roi sr = LogicalToFrameRoi(geom, { 0, 44, 1280, 596 });
            cap.StartRecording(sr.x, sr.y, sr.w, sr.h);
            ProcessCpuSample sc0 = SampleProcessCpu(app.pi.hProcess);
            const double durMs = 1500.0;
            const double tStart = NowMs();
            int step = 0;
            while (NowMs() - tStart < durMs)
            {
                SendWheelDelta(-60);
                step++;
                double target = tStart + step * refreshPeriodMs;
                SleepPreciseMs(target - NowMs());
            }
            ProcessCpuSample sc1 = SampleProcessCpu(app.pi.hProcess);
            auto recs = cap.StopRecording();

            PacingResult pr{};
            pr.name = "scroll";
            pr.durationS = std::max(0.001, sc1.wallS - sc0.wallS);
            pr.totalFrames = (int)recs.size();
            for (const auto& rec : recs)
            {
                if (rec.roiChanged) pr.changedFrames++;
            }
            pr.fps = (double)pr.changedFrames / pr.durationS;
            double expected = displayHz * pr.durationS;
            pr.missedPct = std::clamp(100.0 * (1.0 - (double)pr.changedFrames / std::max(1.0, expected)), 0.0, 100.0);
            pr.cpuMsPerFrame = pr.changedFrames > 0 ? CpuMsBetween(sc0, sc1) / (double)pr.changedFrames : 0.0;
            pr.ok = pr.changedFrames > 0;
            pacing.push_back(pr);
        }
    }

    cap.Stop();
    app.Kill();
    SetCursorPos(savedCursor.x, savedCursor.y);

    // Compute binary size
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    double exeKb = 0.0;
    if (GetFileAttributesExW(wExe.c_str(), GetFileExInfoStandard, &fad))
    {
        uint64_t sz = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
        exeKb = (double)sz / 1024.0;
    }

    // Format single-line JSON result
    std::ostringstream js;
    js.setf(std::ios::fixed);
    js.precision(2);
    js << "{";
    js << "\"framework\":\"" << JsonEscape(framework) << "\",";
    js << "\"scenario\":\"" << JsonEscape(scenario) << "\",";
    js << "\"rows\":" << rows << ",";
    js << "\"display_hz\":" << displayHz << ",";
    js << "\"client_w\":" << geom.clientW << ",\"client_h\":" << geom.clientH << ",";
    js << "\"scale\":" << geom.scaleX << ",";
    js << "\"exe_kb\":" << exeKb << ",";
    js << "\"layout_passed\":" << layoutMatched << ",\"layout_total\":" << layoutTotal << ",";
    js << "\"layout_mismatches\":\"" << JsonEscape(layoutMismatches) << "\",";
    js << "\"startup_ms\":" << startupMs << ",";
    js << "\"working_set_mb\":" << mem.workingSetMb << ",";
    js << "\"private_mb\":" << mem.privateMb << ",";
    js << "\"idle_cpu_ms_per_s\":" << idleCpuMsPerS << ",";
    js << "\"idle_fps\":" << idleFps << ",";
    js << "\"probes\":{";
    for (size_t i = 0; i < probes.size(); i++)
    {
        const auto& p = probes[i];
        if (i) js << ",";
        js << "\"" << p.name << "\":{"
           << "\"ok\":" << (p.ok ? "true" : "false")
           << ",\"samples\":" << p.samples
           << ",\"timeouts\":" << p.timeouts
           << ",\"p50_ms\":" << p.p50Ms
           << ",\"p95_ms\":" << p.p95Ms
           << ",\"cpu_ms\":" << p.cpuMs << "}";
    }
    js << "},\"pacing\":{";
    for (size_t i = 0; i < pacing.size(); i++)
    {
        const auto& p = pacing[i];
        if (i) js << ",";
        js << "\"" << p.name << "\":{"
           << "\"ok\":" << (p.ok ? "true" : "false")
           << ",\"changed\":" << p.changedFrames
           << ",\"total\":" << p.totalFrames
           << ",\"fps\":" << p.fps
           << ",\"missed_pct\":" << p.missedPct
           << ",\"cpu_ms_per_frame\":" << p.cpuMsPerFrame << "}";
    }
    js << "}}";

    std::string line = js.str();
    printf("%s\n", line.c_str());

    if (!outPath.empty())
    {
        std::ofstream of(outPath, std::ios::app);
        of << line << "\n";
    }

    RoUninitialize();
    timeEndPeriod(1);
    return 0;
}
