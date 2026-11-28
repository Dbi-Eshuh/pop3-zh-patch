// Real D3D9 regression test: fullscreen requests must remain windowed, while
// the backbuffer follows game settings and the Windows display mode stays put.
// Run from build beside the proxy d3d9.dll; no game files or saves are needed.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>

static void check(bool ok, const char* what) {
    if (!ok) { fprintf(stderr, "FAIL: %s\n", what); exit(1); }
}

int main() {
    DEVMODEA before = {}; before.dmSize = sizeof(before);
    check(EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &before), "initial desktop mode");
    WNDCLASSA wc = {}; wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "Pop3ZhDisplayTest";
    RegisterClassA(&wc);
    HWND window = CreateWindowA(wc.lpszClassName, "Display regression", WS_OVERLAPPEDWINDOW,
                                0, 0, 800, 600, NULL, NULL, wc.hInstance, NULL);
    check(window != NULL, "test window");
    HMODULE dll = LoadLibraryA(".\\d3d9.dll");
    check(dll != NULL, "load proxy");
    auto create = (IDirect3D9* (__stdcall*)(UINT))GetProcAddress(dll, "Direct3DCreate9");
    check(create != NULL, "proxy export");
    IDirect3D9* d3d = create(D3D_SDK_VERSION);
    check(d3d != NULL, "Direct3DCreate9");
    IDirect3DDevice9* dev = NULL;
    const UINT sizes[][2] = {{800,600}, {2560,1440}, {1280,720}, {2560,1440}};
    for (auto& size : sizes) {
        D3DPRESENT_PARAMETERS pp = {};
        pp.BackBufferWidth = size[0]; pp.BackBufferHeight = size[1];
        pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.BackBufferCount = 1;
        pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = window;
        pp.Windowed = FALSE; pp.FullScreen_RefreshRateInHz = 60;
        pp.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
        HRESULT hr = dev ? dev->Reset(&pp) : d3d->CreateDevice(0, D3DDEVTYPE_HAL, window,
                    D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev);
        printf("request=%ux%u hr=%08lx windowed=%d\n", size[0], size[1], hr, pp.Windowed);
        check(SUCCEEDED(hr), "create/reset");
        IDirect3DSwapChain9* chain = NULL;
        check(SUCCEEDED(dev->GetSwapChain(0, &chain)), "swap chain");
        D3DPRESENT_PARAMETERS actual = {};
        chain->GetPresentParameters(&actual); chain->Release();
        check(actual.Windowed && actual.FullScreen_RefreshRateInHz == 0, "actual windowed mode");
        check(actual.BackBufferWidth == size[0] && actual.BackBufferHeight == size[1], "render size");
        DEVMODEA after = {}; after.dmSize = sizeof(after);
        check(EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &after), "current desktop mode");
        check(before.dmPelsWidth == after.dmPelsWidth && before.dmPelsHeight == after.dmPelsHeight &&
              before.dmDisplayFrequency == after.dmDisplayFrequency, "desktop unchanged");
        RECT rect; GetWindowRect(window, &rect);
        MONITORINFO monitor = {sizeof(monitor)};
        GetMonitorInfoA(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
        check(rect.right-rect.left==(LONG)size[0] && rect.bottom-rect.top==(LONG)size[1], "borderless render size without stretching");
        check(rect.left==monitor.rcMonitor.left+((monitor.rcMonitor.right-monitor.rcMonitor.left)-(LONG)size[0])/2 &&
              rect.top==monitor.rcMonitor.top+((monitor.rcMonitor.bottom-monitor.rcMonitor.top)-(LONG)size[1])/2, "centered on monitor");
        check(!(GetWindowLongA(window, GWL_STYLE) & WS_CAPTION), "no caption");
    }
    dev->Release(); d3d->Release(); DestroyWindow(window);
    printf("PASS: desktop stayed %lux%lu @ %lu Hz through create and three resets\n",
           before.dmPelsWidth, before.dmPelsHeight, before.dmDisplayFrequency);
}
