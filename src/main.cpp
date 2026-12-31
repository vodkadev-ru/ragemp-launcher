#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <shellapi.h>
#include <string>
#include <shobjidl.h>
#include "direct.h"
#pragma comment(lib,"ws2_32.lib")
#pragma comment(lib,"ole32.lib")
#include <cstdio>
#include <cstring>

#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")

static HWND                    g_hwnd               = nullptr;
static ID3D11Device*           g_pd3dDevice         = nullptr;
static ID3D11DeviceContext*    g_pd3dContext        = nullptr;
static IDXGISwapChain*         g_pSwapChain         = nullptr;
static ID3D11RenderTargetView* g_mainRTV            = nullptr;
static bool                    g_running            = true;
static UINT                    g_resizeWidth        = 0;
static UINT                    g_resizeHeight       = 0;

constexpr int    WINDOW_W       = 640;
constexpr int    WINDOW_H       = 505;
constexpr int    TITLE_BAR_H    = 32;
constexpr int    RESIZE_BORDER  = 0;   

struct AppState {
    char        server[128] = "192.168.0.32";
    char        port[8]     = "22005";
    std::string statusMsg;
    bool        statusIsError = false;
    DWORD       statusUntil   = 0;  
};
static AppState g_app;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
static LRESULT WINAPI WndProc(HWND, UINT, WPARAM, LPARAM);
static bool CreateDeviceD3D(HWND hWnd);
static void CleanupDeviceD3D();
static void CreateRenderTarget();
static void CleanupRenderTarget();
static void ApplyDarkTheme();
static void DrawUI();
static void OnConnect();
static void SetStatus(const std::string& msg, bool isError) {
    g_app.statusMsg=msg;
    g_app.statusIsError=isError;
    g_app.statusUntil=GetTickCount()+6000;
}

static bool WriteRegistry(const char* valueName, const char* value)
{
    HKEY hKey;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\RAGE-MP", 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr,
                        &hKey, nullptr) != ERROR_SUCCESS)
        return false;
    LONG r = RegSetValueExA(hKey, valueName, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(value),
                            static_cast<DWORD>(strlen(value) + 1));
    RegCloseKey(hKey);
    return r == ERROR_SUCCESS;
}

static std::wstring GetLauncherDir()
{
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf);
    return p.substr(0, p.find_last_of(L"\\/"));
}

static bool IsFile(const std::wstring& path)
{
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

static std::wstring FindRageDir()
{
    const auto dir = GetLauncherDir();
    for (const auto& candidate : {dir, dir + L"\\RAGEMP"}) {
        if (IsFile(candidate + L"\\updater.exe") && IsFile(candidate + L"\\ragemp_v.exe"))
            return candidate;
    }
    return L"D:\\RAGEMP";
}

static std::wstring rageDir;
static bool useOffline, quick=true;
static direct::Session session;
static const wchar_t* prefs=L"Software\\TinyRageLauncher";

static std::string Utf8(const std::wstring& s) {
    std::string out(WideCharToMultiByte(CP_UTF8,0,s.c_str(),-1,nullptr,0,nullptr,nullptr),0);
    WideCharToMultiByte(CP_UTF8,0,s.c_str(),-1,out.data(),(int)out.size(),nullptr,nullptr);
    out.pop_back();
    return out;
}

static bool ValidIP(const char* ip) {
    IN_ADDR addr{};
    return InetPtonA(AF_INET,ip,&addr)==1 && addr.S_un.S_addr!=0 && addr.S_un.S_addr!=INADDR_NONE;
}
static bool ValidPort(const char* port) {
    return *port && strspn(port,"0123456789")==strlen(port) && atoi(port)>0 && atoi(port)<=65535;
}
static void LoadSettings() {
    wchar_t path[32768]{};
    DWORD n=sizeof(path);
    rageDir=RegGetValueW(HKEY_CURRENT_USER,prefs,L"Path",RRF_RT_REG_SZ,nullptr,path,&n)==ERROR_SUCCESS
        ? path : FindRageDir();
    char ip[128]{},port[8]{};
    n=sizeof(ip);
    if(!RegGetValueA(HKEY_CURRENT_USER,"Software\\TinyRageLauncher","IP",RRF_RT_REG_SZ,nullptr,ip,&n) && ValidIP(ip))
        strcpy_s(g_app.server,ip);
    n=sizeof(port);
    if(!RegGetValueA(HKEY_CURRENT_USER,"Software\\TinyRageLauncher","Port",RRF_RT_REG_SZ,nullptr,port,&n) && ValidPort(port))
        strcpy_s(g_app.port,port);
    DWORD flags=3;
    n=sizeof(flags);
    RegGetValueW(HKEY_CURRENT_USER,prefs,L"Mode",RRF_RT_REG_DWORD,nullptr,&flags,&n);
    useOffline=(flags&1) && IsFile(rageDir+L"\\updater.patched.exe");
    quick=(flags&2)!=0;
}
static void SaveSettings() {
    HKEY key;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,prefs,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)) return;
    RegSetValueExW(key,L"Path",0,REG_SZ,(const BYTE*)rageDir.c_str(),DWORD((rageDir.size()+1)*2));
    DWORD flags=(useOffline?1:0)|(quick?2:0);
    RegSetValueExW(key,L"Mode",0,REG_DWORD,(const BYTE*)&flags,sizeof(flags));
    if(ValidIP(g_app.server) && ValidPort(g_app.port)){
        RegSetValueExA(key,"IP",0,REG_SZ,(const BYTE*)g_app.server,DWORD(strlen(g_app.server)+1));
        RegSetValueExA(key,"Port",0,REG_SZ,(const BYTE*)g_app.port,DWORD(strlen(g_app.port)+1));
    }
    RegCloseKey(key);
}
static void Browse() {
    IFileOpenDialog* dlg=nullptr;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg)))) {
        SetStatus("Не удалось открыть выбор папки",true);
        return;
    }
    dlg->SetOptions(FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Папка RAGE MP с файлом ragemp_v.exe");
    IShellItem* item=nullptr;
    if(SUCCEEDED(SHCreateItemFromParsingName(rageDir.c_str(),nullptr,IID_PPV_ARGS(&item)))){
        dlg->SetFolder(item);
        item->Release();
    }
    if(SUCCEEDED(dlg->Show(g_hwnd)) && SUCCEEDED(dlg->GetResult(&item))){
        PWSTR path=nullptr;
        if(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))){
            std::wstring dir=path;
            CoTaskMemFree(path);
            if(IsFile(dir+L"\\ragemp_v.exe") && (IsFile(dir+L"\\updater.exe") || IsFile(dir+L"\\updater.patched.exe"))){
                rageDir=dir;
                useOffline=IsFile(dir+L"\\updater.patched.exe");
                SaveSettings();
                SetStatus("Папка сохранена",false);
            } else SetStatus("Выбери папку с ragemp_v.exe и обновлятором",true);
        }
        item->Release();
    }
    dlg->Release();
}

static bool SpawnUpdater(const std::wstring& exe)
{

    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.hwnd = g_hwnd;
    info.lpVerb = L"open";
    info.lpFile = exe.c_str();
    info.lpDirectory = rageDir.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info)) {
        const DWORD error = GetLastError();
        if (error == ERROR_CANCELLED) {
            SetStatus("Запуск отменён", true);
        } else {
            SetStatus("Ошибка запуска (код " + std::to_string(error) + ")", true);
        }
        return false;
    }
    return true;
}

static void OnConnect() {
    if(session.pending()) return;
    if(!ValidIP(g_app.server)) return SetStatus("Введи IPv4, например 192.168.0.32",true);
    if(!ValidPort(g_app.port)) return SetStatus("Порт должен быть от 1 до 65535",true);
    const auto port=std::to_string(atoi(g_app.port));
    strcpy_s(g_app.port,port.c_str());
    const auto exe=rageDir+(useOffline?L"\\updater.patched.exe":L"\\updater.exe");
    if(!IsFile(exe) || !IsFile(rageDir+L"\\ragemp_v.exe"))
        return SetStatus("Проверь папку RAGE MP и выбранный режим",true);
    SaveSettings();
    if(quick && !session.install(rageDir,g_app.server,g_app.port))
        return SetStatus("Проверь права, версию index.rui и резервную копию",true);
    if(!WriteRegistry("launch2.ip",g_app.server) || !WriteRegistry("launch2.port",g_app.port)){
        session.restore();
        return SetStatus("Не удалось сохранить адрес в реестре RAGE MP",true);
    }
    if(!SpawnUpdater(exe)) {
        session.restore();
        return;
    }
    session.until=GetTickCount64()+45000;
    SetStatus("Запуск RAGE MP…",false);
}
static ImFont *body,*captionFont,*hero,*bold;
static void LoadFonts() {
    auto& io=ImGui::GetIO();
    auto load=[&](float size,bool heavy){
        return io.Fonts->AddFontFromFileTTF(heavy?"C:\\Windows\\Fonts\\segoeuib.ttf":"C:\\Windows\\Fonts\\segoeui.ttf",
            size,nullptr,io.Fonts->GetGlyphRangesCyrillic());
    };
    body=load(18,false); captionFont=load(16,false); hero=load(42,true); bold=load(20,true);
}
static void ApplyDarkTheme() {
    auto& s=ImGui::GetStyle();
    s.WindowPadding={0,0}; s.WindowBorderSize=0; s.FrameRounding=9;
    s.FramePadding={14,11}; s.ItemSpacing={8,6};
    auto c=s.Colors;
    c[ImGuiCol_WindowBg]={.055f,.063f,.095f,1};
    c[ImGuiCol_FrameBg]={.115f,.13f,.19f,1};
    c[ImGuiCol_FrameBgHovered]={.16f,.18f,.25f,1};
    c[ImGuiCol_FrameBgActive]={.19f,.20f,.30f,1};
    c[ImGuiCol_Button]={.17f,.18f,.25f,1};
    c[ImGuiCol_ButtonHovered]={.26f,.26f,.36f,1};
    c[ImGuiCol_ButtonActive]={.32f,.33f,.44f,1};
    c[ImGuiCol_CheckMark]={1,.62f,.34f,1};
}
static void DrawUI() {
    if(session.pending() && GetTickCount64()>=session.until){
        if(!session.restore()) SetStatus("Не удалось вернуть index.rui. Закрой RAGE MP.",true);
        else SetStatus("Исходное меню RAGE MP восстановлено",false);
    }
    ImGui::SetNextWindowPos({0,0}); ImGui::SetNextWindowSize({WINDOW_W,WINDOW_H});
    ImGui::Begin("##root",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoScrollWithMouse);
    auto d=ImGui::GetWindowDrawList();
    const auto white=IM_COL32(248,248,255,255), dim=IM_COL32(173,180,205,255), orange=IM_COL32(255,157,86,255);
    auto label=[&](float x,float y,const char* t,ImFont* f,ImU32 col){
        d->AddText(f,f->FontSize,{x,y},col,t);
    };
    auto pos=[](float x,float y){ ImGui::SetCursorPos({x,y}); };
    d->AddRectFilledMultiColor({0,0},{640,174},IM_COL32(24,22,44,255),IM_COL32(71,48,102,255),
        IM_COL32(255,116,75,255),IM_COL32(34,28,58,255));
    d->AddCircleFilled({495,99},62,IM_COL32(255,164,92,42),80);
    d->AddCircleFilled({495,99},49,IM_COL32(255,194,115,255),80);
    for(int i=0;i<6;++i) d->AddRectFilled({441,98.f+i*7},{550,99.f+i*7.5f},IM_COL32(216,102,91,255));
    for(int layer=0;layer<2;layer++){
        float x=262;
        for(int i=0;x<640;i++){
            float w=12.f+(i*17+layer*11)%23;
            float y=151.f-(i*37+layer*13)%49+layer*17;
            if(i==6 || i==12) y-=34;
            auto shade=layer?IM_COL32(19,19,34,255):IM_COL32(62,41,76,255);
            d->AddRectFilled({x,y},{x+w+1,174},shade);
            if(i%3==0) d->AddRectFilled({x+5,y-9},{x+7,y},shade);
            for(float a=x+4;a<x+w-3;a+=6) for(float b=y+5;b<164;b+=7)
                if((int(a+b*3)%11)<3) d->AddRectFilled({a,b},{a+2,b+3},IM_COL32(255,188,128,135));
            x+=w;
        }
    }
    d->AddRectFilledMultiColor({0,120},{640,175},0,0,IM_COL32(14,16,24,255),IM_COL32(14,16,24,255));
    label(32,18,"R A G E   /   M P",captionFont,orange);
    label(30,62,"На сервер",hero,white);
    label(33,115,"Прямое подключение",body,dim);
    pos(550,6);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{5,3});
    if(ImGui::Button("-",{36,28})) ShowWindow(g_hwnd,SW_MINIMIZE);
    ImGui::SameLine();
    if(ImGui::Button("X",{36,28})) g_running=false;
    ImGui::PopStyleVar();
    ImGui::BeginDisabled(session.pending());
    label(32,184,"Папка RAGE MP",captionFont,dim);
    auto path=Utf8(rageDir);
    pos(32,209); ImGui::SetNextItemWidth(451);
    ImGui::InputText("##path",path.data(),path.size()+1,ImGuiInputTextFlags_ReadOnly);
    if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s",path.c_str());
    pos(495,209); if(ImGui::Button("Выбрать",{113,40})) Browse();
    label(32,266,"IP сервера",captionFont,dim); label(459,266,"Порт",captionFont,dim);
    pos(32,290); ImGui::SetNextItemWidth(415);
    ImGui::InputTextWithHint("##ip","127.0.0.1",g_app.server,sizeof(g_app.server),ImGuiInputTextFlags_CharsDecimal);
    pos(459,290); ImGui::SetNextItemWidth(149);
    ImGui::InputTextWithHint("##port","22005",g_app.port,sizeof(g_app.port),ImGuiInputTextFlags_CharsDecimal);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{3,3});
    pos(32,351); ImGui::Checkbox("Без меню RAGE MP",&quick);
    if(ImGui::IsItemHovered()) ImGui::SetTooltip("Временно пропускает меню и запускает указанный сервер");
    pos(344,351); ImGui::Checkbox("Без обновлений",&useOffline);
    if(ImGui::IsItemHovered()) ImGui::SetTooltip("Требуется updater.patched.exe в папке клиента");
    ImGui::PopStyleVar();
    pos(32,398);
    ImGui::PushStyleColor(ImGuiCol_Button,orange);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,IM_COL32(255,181,125,255));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,IM_COL32(234,132,72,255));
    ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32(34,23,26,255));
    ImGui::PushFont(bold);
    bool pressed=ImGui::Button(session.pending()?"Запуск RAGE MP…":"Подключиться",{576,53});
    ImGui::PopFont(); ImGui::PopStyleColor(4);
    ImGui::EndDisabled();
    if(pressed || ImGui::IsKeyPressed(ImGuiKey_Enter,false)) OnConnect();
    if(!g_app.statusMsg.empty() && GetTickCount()<g_app.statusUntil)
        label(32,466,g_app.statusMsg.c_str(),captionFont,g_app.statusIsError?IM_COL32(255,125,126,255):white);
    else if(session.pending()) label(32,466,"Возвращаем исходное меню через 45 секунд после запуска",captionFont,dim);
    else label(32,466,"Папка и адрес сохраняются на этом компьютере",captionFont,dim);
    ImGui::End();
}
static bool CreateDeviceD3D(HWND hWnd)
{
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount         = 2;
    sd.BufferDesc.Width    = 0;
    sd.BufferDesc.Height   = 0;
    sd.BufferDesc.Format   = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator   = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags                = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage          = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow         = hWnd;
    sd.SampleDesc.Count     = 1;
    sd.SampleDesc.Quality   = 0;
    sd.Windowed             = TRUE;
    sd.SwapEffect           = DXGI_SWAP_EFFECT_DISCARD;

    UINT createFlags = 0;
    D3D_FEATURE_LEVEL fl;
    D3D_FEATURE_LEVEL flArray[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createFlags,
        flArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain,
        &g_pd3dDevice, &fl, &g_pd3dContext);

    if (FAILED(hr)) return false;

    CreateRenderTarget();
    return true;
}

static void CleanupDeviceD3D()
{
    CleanupRenderTarget();
    if (g_pSwapChain)  { g_pSwapChain->Release();  g_pSwapChain  = nullptr; }
    if (g_pd3dContext) { g_pd3dContext->Release(); g_pd3dContext = nullptr; }
    if (g_pd3dDevice)  { g_pd3dDevice->Release();  g_pd3dDevice  = nullptr; }
}

static void CreateRenderTarget()
{
    ID3D11Texture2D* backBuf = nullptr;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&backBuf));
    if (backBuf) {
        g_pd3dDevice->CreateRenderTargetView(backBuf, nullptr, &g_mainRTV);
        backBuf->Release();
    }
}

static void CleanupRenderTarget()
{
    if (g_mainRTV) { g_mainRTV->Release(); g_mainRTV = nullptr; }
}

static LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;

    switch (msg) {
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED) {
            g_resizeWidth  = (UINT)LOWORD(lParam);
            g_resizeHeight = (UINT)HIWORD(lParam);
        }
        return 0;

    case WM_SYSCOMMAND:
        if ((wParam & 0xFFF0) == SC_KEYMENU) return 0;  
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    case WM_NCCALCSIZE:
        if (wParam == TRUE) return 0;
        break;

    case WM_NCHITTEST: {
        POINT p = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ScreenToClient(hWnd, &p);
        if (p.y >= 0 && p.y < TITLE_BAR_H && p.x < 548)
            return HTCAPTION;
        return HTCLIENT;
    }
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int)
{
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    LoadSettings();
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"RageLauncherCls";
    wc.hIcon         = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int x  = (sw - WINDOW_W) / 2;
    int y  = (sh - WINDOW_H) / 2;

    g_hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"RAGE MP | Direct",
        WS_POPUP,                            
        x, y, WINDOW_W, WINDOW_H,
        nullptr, nullptr, hInst, nullptr);

    {
        DWM_WINDOW_CORNER_PREFERENCE pref = DWMWCP_ROUND;
        DwmSetWindowAttribute(g_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE,
                              &pref, sizeof(pref));
    }

    if (!CreateDeviceD3D(g_hwnd)) {
        CleanupDeviceD3D();
        UnregisterClassW(wc.lpszClassName, hInst);
        MessageBoxW(nullptr, L"Failed to initialize D3D11", L"RAGE Launcher", MB_ICONERROR);
        return 1;
    }

    ShowWindow(g_hwnd, SW_SHOWDEFAULT);
    UpdateWindow(g_hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;

    LoadFonts();
    ApplyDarkTheme();

    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dContext);

    MSG msg{};
    while (g_running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) g_running = false;
        }
        if (!g_running) break;

        if (g_resizeWidth && g_resizeHeight) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, g_resizeWidth, g_resizeHeight,
                                        DXGI_FORMAT_UNKNOWN, 0);
            g_resizeWidth = g_resizeHeight = 0;
            CreateRenderTarget();
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        DrawUI();

        ImGui::Render();
        const float clear[4] = { 0.06f, 0.06f, 0.07f, 1.00f };
        g_pd3dContext->OMSetRenderTargets(1, &g_mainRTV, nullptr);
        g_pd3dContext->ClearRenderTargetView(g_mainRTV, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_pSwapChain->Present(1, 0);
    }

    SaveSettings();
    if(!session.restore())
        MessageBoxW(nullptr,L"Верни файл index.rui.direct-original в папке rui под именем index.rui после закрытия игры.",L"RAGE MP",MB_ICONWARNING);
    CoUninitialize();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    DestroyWindow(g_hwnd);
    UnregisterClassW(wc.lpszClassName, hInst);
    return 0;
}
