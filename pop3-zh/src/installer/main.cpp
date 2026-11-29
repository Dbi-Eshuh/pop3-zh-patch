#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <winhttp.h>
#include <filesystem>
#include <fstream>
#include <regex>
#include <string>
#include <vector>
#include <thread>
#include <cassert>
#include <cmath>
#include "../caption_geometry.h"

namespace fs = std::filesystem;
static const wchar_t* kCurrentVersion = L"v1.0.0";
static const wchar_t* kReleasesUrl = L"https://github.com/Dbi-Eshuh/pop3-zh-patch/releases/latest";
static fs::path packageDir;
static HWND mainWindow, directoryBox, borderlessBox, statusBox, installButton, restoreButton, browseButton, findButton;
static HWND subtitleBoxes[4], defaultsButton, updateButton;
static const wchar_t* subtitleDefaults[] = {L"3.3", L"3", L"4.5", L"3"};
static const char* subtitleKeys[] = {"dialogue_height", "dialogue_bottom", "movie_height", "movie_bottom"};
struct SubtitleOptions { double value[4] = {3.3, 3.0, 4.5, 3.0}; };
static HFONT uiFont, boldFont, hintFont, titleFont;
static HBRUSH bgBrush;
static bool busy = false, hasNewVersion = false;
static std::wstring latestTagUrl = kReleasesUrl;
static const UINT Finished = WM_APP + 1;
static const UINT UpdateChecked = WM_APP + 2;
enum { Directory=100, Browse, Find, Borderless, Install, Restore, Defaults, CheckUpdate };

static std::wstring wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring out(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}
static std::string read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
static std::vector<std::wstring> vdf_values(const std::string& data, const std::string& key) {
    static const std::regex pair(R"vdf("((?:\\.|[^"\\])*)"\s*"((?:\\.|[^"\\])*)")vdf");
    std::vector<std::wstring> out;
    for (auto it=std::sregex_iterator(data.begin(), data.end(), pair); it!=std::sregex_iterator(); ++it) {
        if ((*it)[1] != key) continue;
        std::string value=(*it)[2], decoded;
        for (size_t i=0; i<value.size(); ++i) {
            if (value[i]=='\\' && i+1<value.size()) ++i;
            decoded += value[i];
        }
        out.push_back(wide(decoded));
    }
    return out;
}
static std::wstring registry(HKEY root, const wchar_t* key, const wchar_t* value, REGSAM view=0) {
    HKEY handle;
    if (RegOpenKeyExW(root,key,0,KEY_READ|view,&handle)!=ERROR_SUCCESS) return {};
    wchar_t data[32768]; DWORD bytes=sizeof(data), type=0;
    LONG result=RegQueryValueExW(handle,value,nullptr,&type,(BYTE*)data,&bytes);
    RegCloseKey(handle);
    return result==ERROR_SUCCESS && type==REG_SZ ? std::wstring(data) : std::wstring();
}
static void add_game(std::vector<std::wstring>& games, const fs::path& p) {
    std::error_code ec;
    if (p.empty() || !fs::is_regular_file(p/L"POP3.EXE",ec)) return;
    auto normalized=fs::absolute(p).lexically_normal().wstring();
    for (const auto& old:games) if (!_wcsicmp(old.c_str(),normalized.c_str())) return;
    games.push_back(normalized);
}
static void scan_subkeys(std::vector<std::wstring>& games, HKEY root, const wchar_t* parentKey, const wchar_t* valueName, REGSAM view=0) {
    HKEY handle;
    if (RegOpenKeyExW(root, parentKey, 0, KEY_READ | view, &handle) != ERROR_SUCCESS) return;
    wchar_t subkey[256];
    for (DWORD i = 0, len = 256; RegEnumKeyExW(handle, i, subkey, &len, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS; ++i, len = 256) {
        std::wstring full = std::wstring(parentKey) + L"\\" + subkey;
        add_game(games, registry(root, full.c_str(), valueName, view));
    }
    RegCloseKey(handle);
}
static std::vector<std::wstring> find_games() {
    std::vector<std::wstring> games;
    add_game(games,packageDir); add_game(games,packageDir.parent_path());
    const wchar_t* uninstalls[] = {
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Steam App 13530",
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Prince of Persia The Two Thrones",
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Prince of Persia: The Two Thrones",
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Prince of Persia - The Two Thrones",
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{504D880E-00B6-456D-A033-8A776071E12E}",
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\1207659069_is1"
    };
    for (REGSAM view:{KEY_WOW64_32KEY,KEY_WOW64_64KEY}) {
        for (const wchar_t* key : uninstalls)
            add_game(games,registry(HKEY_LOCAL_MACHINE,key,L"InstallLocation",view));
        // Ubisoft Connect / Uplay & retail DVD Ubisoft registry keys
        for (const wchar_t* ubiKey : {
            L"Software\\Ubisoft\\Prince of Persia The Two Thrones",
            L"Software\\Ubisoft\\Prince of Persia: The Two Thrones",
            L"Software\\Ubisoft\\Prince of Persia - The Two Thrones"
        }) {
            add_game(games,registry(HKEY_LOCAL_MACHINE,ubiKey,L"InstallDir",view));
            add_game(games,registry(HKEY_LOCAL_MACHINE,ubiKey,L"InstallationDirectory",view));
            scan_subkeys(games, HKEY_LOCAL_MACHINE, ubiKey, L"InstallDir", view);
            scan_subkeys(games, HKEY_LOCAL_MACHINE, ubiKey, L"InstallationDirectory", view);
        }
        scan_subkeys(games, HKEY_LOCAL_MACHINE, L"Software\\Ubisoft\\Launcher\\Installs", L"InstallDir", view);
        // GOG Galaxy & offline installer registry keys
        scan_subkeys(games, HKEY_LOCAL_MACHINE, L"Software\\GOG.com\\Games", L"path", view);
        scan_subkeys(games, HKEY_LOCAL_MACHINE, L"Software\\GOG.com\\Games", L"PATH", view);
    }
    std::vector<std::wstring> libraries;
    auto steam=registry(HKEY_CURRENT_USER,L"Software\\Valve\\Steam",L"SteamPath");
    if (steam.empty()) steam=registry(HKEY_LOCAL_MACHINE,L"Software\\Valve\\Steam",L"InstallPath",KEY_WOW64_32KEY);
    if (!steam.empty()) {
        libraries.push_back(steam);
        auto extra=vdf_values(read_file(fs::path(steam)/L"steamapps/libraryfolders.vdf"),"path");
        libraries.insert(libraries.end(),extra.begin(),extra.end());
    }
    for (const auto& library:libraries) {
        auto dirs=vdf_values(read_file(fs::path(library)/L"steamapps/appmanifest_13530.acf"),"installdir");
        for (const auto& dir:dirs) add_game(games,fs::path(library)/L"steamapps/common"/dir);
        add_game(games,fs::path(library)/L"steamapps/common/Prince of Persia Two Thrones");
    }
    // Common Ubisoft Connect & Retail DVD default install directories
    for (const wchar_t* common : {
        L"C:\\Program Files (x86)\\Ubisoft\\Ubisoft Game Launcher\\games\\Prince of Persia The Two Thrones",
        L"C:\\Program Files\\Ubisoft\\Ubisoft Game Launcher\\games\\Prince of Persia The Two Thrones",
        L"D:\\Ubisoft Game Launcher\\games\\Prince of Persia The Two Thrones",
        L"C:\\Program Files (x86)\\Ubisoft\\Prince of Persia - The Two Thrones",
        L"C:\\Program Files (x86)\\Ubisoft\\Prince of Persia The Two Thrones",
        L"C:\\Program Files\\Ubisoft\\Prince of Persia - The Two Thrones",
        L"C:\\Program Files\\Ubisoft\\Prince of Persia The Two Thrones",
        L"C:\\GOG Games\\Prince of Persia - The Two Thrones",
        L"D:\\GOG Games\\Prince of Persia - The Two Thrones"
    }) add_game(games, common);
    return games;
}
// Windows command-line quoting, including a directory ending in a backslash.
static std::wstring quote(const std::wstring& arg) {
    std::wstring out=L"\""; unsigned slashes=0;
    for (wchar_t c:arg) {
        if (c==L'\\') { ++slashes; continue; }
        out.append(slashes*(c==L'"'?2:1),L'\\'); slashes=0;
        if (c==L'"') out+=L'\\'; out+=c;
    }
    out.append(slashes*2,L'\\'); return out+L'"';
}
static std::wstring text_of(HWND control) {
    std::wstring value(GetWindowTextLengthW(control)+1,0);
    GetWindowTextW(control,value.data(),(int)value.size()); value.pop_back();
    return value;
}
static void load_option(const std::wstring& path) {
    auto ini=fs::path(path)/L"pop3zh/overlay.ini";
    // Earlier releases are identified by their backup structure, not by a name.
    std::error_code ec;
    if (!fs::exists(ini,ec)) {
        for (const auto& directory:fs::directory_iterator(path,ec)) {
            auto record=read_file(directory.path()/L"patch-backup/state.json");
            if (record.find("\"d3d9.dll\"")!=std::string::npos &&
                record.find("Menu/ENGLISH/")!=std::string::npos) {
                ini=directory.path()/L"overlay.ini"; break;
            }
        }
    }
    bool installed = fs::exists(ini,ec);
    if (installButton) SetWindowTextW(installButton, installed ? L"更新汉化 / 保存设置" : L"安装汉化");
    // overlay.ini is sectionless, so read the same simple key=value as the DLL.
    std::regex setting(R"((?:^|\n)\s*force_windowed\s*=\s*1\s*(?:\r?\n|$))");
    auto data=read_file(ini);
    SendMessageW(borderlessBox,BM_SETCHECK,std::regex_search(data,setting)?BST_CHECKED:BST_UNCHECKED,0);
    for(int i=0; i<4; ++i) {
        std::string key=subtitleKeys[i];
        if(i==1 && data.find("dialogue_bottom")==std::string::npos) key="bottom";
        std::regex entry(std::string(R"((?:^|\n)\s*)")+key+R"(\s*=\s*([0-9.]+))");
        std::smatch match;
        wchar_t value[32];
        bool found=std::regex_search(data,match,entry);
        double num = found ? atof(match[1].str().c_str()) * 100 : 0.0;
        if(found && (i%2==1 || num >= 0.5)) {
            swprintf(value,32,L"%g",num);
            SetWindowTextW(subtitleBoxes[i],value);
        } else SetWindowTextW(subtitleBoxes[i],subtitleDefaults[i]);
    }
}
static void detect() {
    auto games=find_games(); SendMessageW(directoryBox,CB_RESETCONTENT,0,0);
    for (const auto& game:games) SendMessageW(directoryBox,CB_ADDSTRING,0,(LPARAM)game.c_str());
    if (!games.empty()) {
        SendMessageW(directoryBox,CB_SETCURSEL,0,0); load_option(games[0]);
        std::error_code ec;
        bool installed = fs::exists(fs::path(games[0])/L"pop3zh/overlay.ini",ec);
        SetWindowTextW(statusBox, installed
            ? L"已检测到《波斯王子3》（当前已安装汉化）。\r\n修改上方选项后，点击“更新汉化 / 保存设置”即可生效。"
            : L"已自动找到《波斯王子3》游戏目录。\r\n点击“安装汉化”即可开始；也可先在上方调整窗口模式与字幕大小。");
    } else {
        if (installButton) SetWindowTextW(installButton, L"安装汉化");
        SetWindowTextW(statusBox,L"未自动找到游戏。请点击“选择文件夹…”，选到包含 POP3.EXE 的游戏目录。");
    }
}
struct Result { DWORD code; std::wstring message; };
struct UpdateInfo { bool ok = false, newer = false, manual = false; std::wstring tag, url; };

static int compare_versions(const std::wstring& a, const std::wstring& b) {
    auto parse = [](const std::wstring& s) {
        std::vector<int> nums;
        int cur = 0; bool inNum = false;
        for (wchar_t c : s) {
            if (c >= L'0' && c <= L'9') { cur = cur * 10 + (c - L'0'); inNum = true; }
            else if (inNum) { nums.push_back(cur); cur = 0; inNum = false; }
        }
        if (inNum) nums.push_back(cur);
        return nums;
    };
    auto va = parse(a), vb = parse(b);
    size_t n = std::max(va.size(), vb.size());
    for (size_t i = 0; i < n; ++i) {
        int xa = i < va.size() ? va[i] : 0;
        int xb = i < vb.size() ? vb[i] : 0;
        if (xa != xb) return xa < xb ? -1 : 1;
    }
    return 0;
}

static void check_github_update(bool manual) {
    if (manual && updateButton) SetWindowTextW(updateButton, L"正在检查更新…");
    std::thread([manual] {
        auto info = new UpdateInfo();
        info->manual = manual;
        info->url = kReleasesUrl;
        HINTERNET session = WinHttpOpen(L"Pop3ZhPatchInstaller/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (session) {
            WinHttpSetTimeouts(session, 3500, 3500, 4000, 4000);
            HINTERNET connect = WinHttpConnect(session, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
            if (connect) {
                HINTERNET request = WinHttpOpenRequest(connect, L"GET", L"/repos/Dbi-Eshuh/pop3-zh-patch/releases/latest",
                                                       nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
                if (request) {
                    const wchar_t* headers = L"Accept: application/vnd.github+json\r\nUser-Agent: Pop3ZhPatchInstaller\r\n";
                    if (WinHttpSendRequest(request, headers, -1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                        WinHttpReceiveResponse(request, nullptr)) {
                        DWORD status = 0, sz = sizeof(status);
                        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
                        if (status == 200) {
                            std::string body;
                            DWORD avail = 0, read = 0;
                            while (WinHttpQueryDataAvailable(request, &avail) && avail > 0 && body.size() < 65536) {
                                std::vector<char> buf(avail);
                                if (WinHttpReadData(request, buf.data(), avail, &read) && read > 0)
                                    body.append(buf.data(), read);
                                else break;
                            }
                            std::smatch mTag, mUrl;
                            if (std::regex_search(body, mTag, std::regex(R"json("tag_name"\s*:\s*"([^"]+)")json"))) {
                                info->ok = true;
                                info->tag = wide(mTag[1].str());
                                info->newer = compare_versions(kCurrentVersion, info->tag) < 0;
                                if (std::regex_search(body, mUrl, std::regex(R"json("html_url"\s*:\s*"(https://github\.com/[^"]+)")json")))
                                    info->url = wide(mUrl[1].str());
                            }
                        }
                    }
                    WinHttpCloseHandle(request);
                }
                WinHttpCloseHandle(connect);
            }
            WinHttpCloseHandle(session);
        }
        PostMessageW(mainWindow, UpdateChecked, 0, (LPARAM)info);
    }).detach();
}
static Result run_installer(const std::wstring& game, bool restore, bool borderless, SubtitleOptions subtitles = {}) {
    SECURITY_ATTRIBUTES sa={sizeof(sa),nullptr,TRUE}; HANDLE read=nullptr,write=nullptr;
    if (!CreatePipe(&read,&write,&sa,0)) return {1,L"无法创建安装任务。"};
    SetHandleInformation(read,HANDLE_FLAG_INHERIT,0);
    wchar_t system[MAX_PATH]; GetSystemDirectoryW(system,MAX_PATH);
    auto powershell=fs::path(system)/L"WindowsPowerShell/v1.0/powershell.exe";
    auto command=quote(powershell.wstring())+L" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "+
        quote((packageDir/L"install.ps1").wstring())+L" -GameDir "+quote(game)+
        (restore?L" -Restore":L" -Borderless "+std::to_wstring(borderless?1:0));
    if(!restore) {
        const wchar_t* names[]={L" -DialogueSize ",L" -DialogueBottom ",L" -MovieSize ",L" -MovieBottom "};
        for(int i=0;i<4;++i) command+=names[i]+std::to_wstring(subtitles.value[i]);
    }
    STARTUPINFOW si={sizeof(si)}; si.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW;
    si.wShowWindow=SW_HIDE; si.hStdOutput=write; si.hStdError=write;
    si.hStdInput=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr);
    PROCESS_INFORMATION pi={};
    BOOL started=CreateProcessW(powershell.c_str(),command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,
                               nullptr,packageDir.c_str(),&si,&pi);
    CloseHandle(write); if(si.hStdInput!=INVALID_HANDLE_VALUE) CloseHandle(si.hStdInput);
    if (!started) { CloseHandle(read); return {1,L"无法启动 Windows PowerShell。请确认系统组件可用。"}; }
    std::string output; char buffer[2048]; DWORD count;
    while(ReadFile(read,buffer,sizeof(buffer),&count,nullptr) && count) output.append(buffer,count);
    CloseHandle(read); WaitForSingleObject(pi.hProcess,INFINITE);
    DWORD code; GetExitCodeProcess(pi.hProcess,&code); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return {code,wide(output)};
}
static void enable_controls(bool enabled) {
    for(HWND control:{directoryBox,borderlessBox,installButton,restoreButton,browseButton,findButton}) EnableWindow(control,enabled);
    for(HWND control:subtitleBoxes) EnableWindow(control,enabled);
    EnableWindow(defaultsButton,enabled);
}
static void start(bool restore) {
    auto path=text_of(directoryBox); std::vector<std::wstring> valid; add_game(valid,path);
    if(valid.empty()) { SetWindowTextW(statusBox,L"请选择包含 POP3.EXE 的游戏目录。"); return; }
    bool borderless=SendMessageW(borderlessBox,BM_GETCHECK,0,0)==BST_CHECKED;
    SubtitleOptions subtitles;
    if(!restore) for(int i=0;i<4;++i) {
        auto text=text_of(subtitleBoxes[i]); wchar_t* end=nullptr;
        double value=wcstod(text.c_str(),&end);
        if(end==text.c_str() || *end || !std::isfinite(value) ||
            value < (i%2 ? 0 : .5) || value > (i%2 ? 90 : 8)) {
            SetWindowTextW(statusBox,L"参数超出范围：字号大小请填 0.5–8.0，底部距离请填 0–90。");
            SetFocus(subtitleBoxes[i]); return;
        }
        subtitles.value[i]=value;
    }
    busy=true; enable_controls(false);
    SetWindowTextW(statusBox,restore?L"正在还原原版文件，请稍候…":L"正在备份原版文件并写入汉化，请稍候…");
    std::thread([path,restore,borderless,subtitles] {
        auto result=new Result(run_installer(path,restore,borderless,subtitles));
        PostMessageW(mainWindow,Finished,0,(LPARAM)result);
    }).detach();
}
static void browse() {
    IFileOpenDialog* dialog=nullptr;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)))) return;
    DWORD flags; dialog->GetOptions(&flags); dialog->SetOptions(flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM);
    dialog->SetTitle(L"选择包含 POP3.EXE 的游戏目录");
    if(SUCCEEDED(dialog->Show(mainWindow))) {
        IShellItem* item=nullptr;
        if(SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path=nullptr;
            if(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))) {
                SetWindowTextW(directoryBox,path); load_option(path); CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dialog->Release();
}
static int scale(int n) { HDC dc=GetDC(nullptr); int dpi=GetDeviceCaps(dc,LOGPIXELSX); ReleaseDC(nullptr,dc); return MulDiv(n,dpi,96); }
static HWND control(const wchar_t* cls,const wchar_t* label,DWORD style,int x,int y,int w,int h,int id=0,HFONT font=nullptr) {
    HWND hwnd=CreateWindowExW(0,cls,label,WS_CHILD|WS_VISIBLE|style,scale(x),scale(y),scale(w),scale(h),mainWindow,
                              (HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
    SendMessageW(hwnd,WM_SETFONT,(WPARAM)(font?font:uiFont),TRUE); return hwnd;
}
#include "preview.h"
static LRESULT CALLBACK window_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_CTLCOLORSTATIC) {
        HDC hdc=(HDC)wp;
        SetBkMode(hdc,TRANSPARENT);
        SetBkColor(hdc,RGB(250,248,244));
        int id=GetDlgCtrlID((HWND)lp);
        if(id==301) SetTextColor(hdc,RGB(122,110,94));
        else if(id==302) SetTextColor(hdc,RGB(115,90,48));
        else SetTextColor(hdc,RGB(38,34,28));
        return (LRESULT)bgBrush;
    }
    if(msg==WM_PAINT) {
        PAINTSTRUCT ps; HDC hdc=BeginPaint(hwnd,&ps);
        RECT banner={scale(24),scale(72),scale(1056),scale(74)};
        HBRUSH gold=CreateSolidBrush(RGB(205,175,120));
        FillRect(hdc,&banner,gold); DeleteObject(gold);
        EndPaint(hwnd,&ps); return 0;
    }
    if(msg==WM_COMMAND) {
        if((LOWORD(wp)>=200 && LOWORD(wp)<=203 && HIWORD(wp)==EN_CHANGE) ||
            LOWORD(wp)==210 || LOWORD(wp)==211 || LOWORD(wp)==212) refresh_preview();
        switch(LOWORD(wp)) {
        case Browse: browse(); return 0;
        case Find: detect(); return 0;
        case Install: start(false); return 0;
        case Restore: start(true); return 0;
        case Defaults:
            for(int i=0;i<4;++i) SetWindowTextW(subtitleBoxes[i],subtitleDefaults[i]);
            refresh_preview();
            return 0;
        case CheckUpdate:
            if (hasNewVersion) {
                ShellExecuteW(hwnd, L"open", latestTagUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            } else {
                check_github_update(true);
            }
            return 0;
        case Directory:
            if(HIWORD(wp)==CBN_SELCHANGE) {
                int index=(int)SendMessageW(directoryBox,CB_GETCURSEL,0,0);
                int len=(int)SendMessageW(directoryBox,CB_GETLBTEXTLEN,index,0);
                std::wstring selected(len+1,0); SendMessageW(directoryBox,CB_GETLBTEXT,index,(LPARAM)selected.data());
                selected.resize(len); load_option(selected);
            }
            if(HIWORD(wp)==CBN_KILLFOCUS) load_option(text_of(directoryBox));
            return 0;
        }
    }
    if(msg==UpdateChecked) {
        auto info=(UpdateInfo*)lp;
        if(info->ok && info->newer) {
            hasNewVersion=true;
            latestTagUrl=info->url;
            std::wstring btnLabel=L"发现新版本 "+info->tag+L"（点击下载）";
            if(updateButton) SetWindowTextW(updateButton,btnLabel.c_str());
            auto cur=text_of(statusBox);
            std::wstring notice=L"\r\n[GitHub 更新提示] 检测到新版汉化补丁 "+info->tag+
                L"（当前版本 "+kCurrentVersion+L"），点击右上角按钮即可前往 GitHub 下载更新！";
            if(cur.find(L"[GitHub 更新提示]")==std::wstring::npos)
                SetWindowTextW(statusBox,(cur+notice).c_str());
            if(info->manual)
                ShellExecuteW(hwnd, L"open", latestTagUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else {
            if(updateButton) SetWindowTextW(updateButton, L"GitHub 主页 / 检查更新");
            if(info->manual) {
                auto cur=text_of(statusBox);
                std::wstring msgText = info->ok
                    ? (L"\r\n[版本检查] 当前已是最新版本（"+std::wstring(kCurrentVersion)+L"）。已为你打开 GitHub 发布页。")
                    : L"\r\n[版本检查] 暂时无法连接 GitHub API，已直接为你打开浏览器前往 GitHub 发布页查看。";
                SetWindowTextW(statusBox,(cur+msgText).c_str());
                ShellExecuteW(hwnd, L"open", kReleasesUrl, nullptr, nullptr, SW_SHOWNORMAL);
            }
        }
        delete info; return 0;
    }
    if(msg==Finished) {
        auto result=(Result*)lp; busy=false; enable_controls(true);
        load_option(text_of(directoryBox));
        auto message=(result->code?L"操作未完成。\r\n":L"")+result->message;
        if(result->code && (result->message.find(L"拒绝")!=std::wstring::npos ||
                           result->message.find(L"denied")!=std::wstring::npos))
            message+=L"\r\n请关闭窗口后右键以管理员身份运行，再重试。";
        SetWindowTextW(statusBox,message.c_str()); delete result; return 0;
    }
    if(msg==WM_CLOSE) {
        if(busy) { SetWindowTextW(statusBox,L"正在写入文件，请等待本次操作完成后再关闭。"); return 0; }
        DestroyWindow(hwnd); return 0;
    }
    if(msg==WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(hwnd,msg,wp,lp);
}

#ifdef INSTALLER_TEST
int main() {
    auto paths=vdf_values("\"libraryfolders\" { \"0\" { \"path\" \"D:\\\\Steam Library\" } \"1\" { \"path\" \"E:\\\\Games\" } }","path");
    assert(paths.size()==2 && paths[0]==L"D:\\Steam Library" && paths[1]==L"E:\\Games");
    assert(vdf_values("\"installdir\" \"Prince of Persia Two Thrones\"","installdir")[0]==L"Prince of Persia Two Thrones");
    for(const auto& value:{std::wstring(L"D:\\中文 游戏\\"),std::wstring(L"D:\\O'Brien & Games"),std::wstring(L"a\"b")}) {
        int count; auto args=CommandLineToArgvW((L"installer "+quote(value)).c_str(),&count);
        assert(count==2 && value==args[1]); LocalFree(args);
    }
    packageDir=fs::current_path(); auto games=find_games();
    printf("Detected %u game installation(s)\n",(unsigned)games.size());
    int count; auto args=CommandLineToArgvW(GetCommandLineW(),&count);
    if(count==3) {
        packageDir=args[1]; std::wstring game=args[2];
        auto before=read_file(fs::path(game)/L"Menu/ENGLISH/P3InGame.mgb");
        auto result=run_installer(game,false,false); assert(result.code==0);
        assert(result.message.find(L"汉化完成")!=std::wstring::npos);
        assert(read_file(fs::path(game)/L"pop3zh/overlay.ini").find("force_windowed=0")!=std::string::npos);
        result=run_installer(game,false,true); assert(result.code==0);
        assert(read_file(fs::path(game)/L"pop3zh/overlay.ini").find("force_windowed=1")!=std::string::npos);
        result=run_installer(game,true,false); assert(result.code==0);
        assert(read_file(fs::path(game)/L"Menu/ENGLISH/P3InGame.mgb")==before);
        assert(!fs::exists(fs::path(game)/L"d3d9.dll"));
        assert(result.message.find(L"还原完成")!=std::wstring::npos);
        puts("Native installer worker: Unicode path, both display choices, UTF-8 status and restore passed");
    }
    LocalFree(args);
    puts("Installer checks passed: Steam libraries, manifest directory, Unicode and Windows argument quoting");
    return 0;
}
#else
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show) {
    SetProcessDPIAware(); CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    wchar_t exe[32768]; GetModuleFileNameW(nullptr,exe,32768); packageDir=fs::path(exe).parent_path();
    uiFont=CreateFontW(-scale(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    boldFont=CreateFontW(-scale(14),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    hintFont=CreateFontW(-scale(12),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    titleFont=CreateFontW(-scale(22),0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    bgBrush=CreateSolidBrush(RGB(250,248,244));
    WNDCLASSW wc={}; wc.hInstance=instance; wc.lpfnWndProc=window_proc; wc.lpszClassName=L"Pop3ZhPatchInstaller";
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW); wc.hIcon=LoadIcon(nullptr,IDI_APPLICATION); wc.hbrBackground=bgBrush;
    RegisterClassW(&wc);
    RECT bounds={0,0,scale(1080),scale(648)}; DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    AdjustWindowRect(&bounds,style,FALSE);
    mainWindow=CreateWindowW(wc.lpszClassName,L"波斯王子3：王者无双 · 简体中文汉化补丁",style,CW_USEDEFAULT,CW_USEDEFAULT,
                             bounds.right-bounds.left,bounds.bottom-bounds.top,nullptr,nullptr,instance,nullptr);

    control(L"STATIC",L"波斯王子3：王者无双 · 简体中文汉化",0,24,16,620,30,0,titleFont);
    control(L"STATIC",L"古典衬线字库 · 宽屏菜单适配 · 中英双语字幕 · 保留英语原声",0,24,46,660,20,302,boldFont);
    updateButton=control(L"BUTTON",L"GitHub 主页 / 检查更新",WS_TABSTOP,856,24,200,34,CheckUpdate);

    // Group 1: Game directory & display mode
    control(L"BUTTON",L"游戏目录与显示",BS_GROUPBOX,24,84,612,118,0,boldFont);
    control(L"STATIC",L"游戏安装位置（含 POP3.EXE 的文件夹）：",0,40,108,420,20,301,hintFont);
    directoryBox=control(L"COMBOBOX",L"",CBS_DROPDOWN|CBS_AUTOHSCROLL|WS_TABSTOP|WS_VSCROLL,40,130,366,200,Directory);
    browseButton=control(L"BUTTON",L"选择文件夹…",WS_TABSTOP,414,129,102,28,Browse);
    findButton=control(L"BUTTON",L"重新扫描",WS_TABSTOP,524,129,96,28,Find);
    borderlessBox=control(L"BUTTON",L"无边框窗口化运行（不勾选则为游戏默认全屏）",BS_AUTOCHECKBOX|WS_TABSTOP,40,166,580,24,Borderless);

    // Group 2: Subtitle style & layout
    control(L"BUTTON",L"字幕大小与位置",BS_GROUPBOX,24,212,612,216,0,boldFont);
    control(L"STATIC",L"调整下方数值时，右侧画面会实时预览；遇到底部教学提示时字幕会自动上移。",0,40,238,580,20,301,hintFont);
    control(L"STATIC",L"字幕类型",0,40,268,100,22,0,boldFont);
    control(L"STATIC",L"字号大小（画面高度 %）",0,152,268,180,22,0,boldFont);
    control(L"STATIC",L"底部距离（越大越靠上）",0,336,268,185,22,0,boldFont);
    for(int row=0;row<2;++row) {
        int y=296+row*40;
        control(L"STATIC",row?L"过场动画":L"游玩对白",0,40,y+4,100,22);
        subtitleBoxes[row*2]=control(L"EDIT",subtitleDefaults[row*2],WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP,152,y,144,26,200+row*2);
        subtitleBoxes[row*2+1]=control(L"EDIT",subtitleDefaults[row*2+1],WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP,336,y,144,26,201+row*2);
    }
    defaultsButton=control(L"BUTTON",L"重置为默认",WS_TABSTOP,502,314,116,30,Defaults);
    control(L"STATIC",L"注：中英双语上下排版，英文字号会自动按中文字号的 2/3 缩放。",0,40,376,580,18,301,hintFont);
    control(L"STATIC",L"修改选项后，请点击下方“安装汉化 / 保存设置”写入游戏目录（需先关闭游戏）。",0,40,398,580,18,301,hintFont);

    // Action buttons & status log
    installButton=control(L"BUTTON",L"安装汉化",BS_DEFPUSHBUTTON|WS_TABSTOP,24,444,216,40,Install,boldFont);
    restoreButton=control(L"BUTTON",L"卸载并还原原版",WS_TABSTOP,254,444,160,40,Restore);
    control(L"STATIC",L"安装时自动备份原版文件\r\n不改动 EXE 与游戏存档",0,430,446,204,36,301,hintFont);
    statusBox=control(L"EDIT",L"",WS_BORDER|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL|WS_TABSTOP,24,498,612,126);

    // Group 3: Right pane live preview
    control(L"BUTTON",L"字幕效果预览",BS_GROUPBOX,652,84,404,540,0,boldFont);
    control(L"STATIC",L"屏幕比例：",0,668,112,72,22);
    previewAspect=control(L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP,742,109,88,120,210);
    for(auto label:{L"16:9",L"16:10",L"4:3"}) SendMessageW(previewAspect,CB_ADDSTRING,0,(LPARAM)label);
    SendMessageW(previewAspect,CB_SETCURSEL,0,0);
    control(L"STATIC",L"预览画面：",0,842,112,74,22);
    previewType=control(L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP,918,109,122,100,211);
    for(auto label:{L"游玩对白",L"过场动画"}) SendMessageW(previewType,CB_ADDSTRING,0,(LPARAM)label);
    SendMessageW(previewType,CB_SETCURSEL,0,0);
    previewTutorial=control(L"BUTTON",L"预览教学提示出现时的字幕避让效果",BS_AUTOCHECKBOX|WS_TABSTOP,668,142,372,24,212);
    WNDCLASSW previewClass={};previewClass.hInstance=instance;previewClass.lpfnWndProc=preview_proc;
    previewClass.lpszClassName=L"Pop3SubtitlePreview";RegisterClassW(&previewClass);
    previewWindow=control(previewClass.lpszClassName,L"",0,668,172,372,418);
    control(L"STATIC",L"上图为字幕在屏幕中的位置示意，下图为字幕样式放大预览。",0,668,596,372,20,301,hintFont);
    detect(); check_github_update(false); ShowWindow(mainWindow,show); UpdateWindow(mainWindow);
    MSG msg; while(GetMessageW(&msg,nullptr,0,0)>0) if(!IsDialogMessageW(mainWindow,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    DeleteObject(uiFont); DeleteObject(boldFont); DeleteObject(hintFont); DeleteObject(titleFont); DeleteObject(bgBrush);
    CoUninitialize(); return 0;
}
#endif
