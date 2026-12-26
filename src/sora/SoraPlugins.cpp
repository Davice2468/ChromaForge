// Sora Plugins: Windows installer and per-After-Effects-session update monitor.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <set>
#include <string>
#include <vector>
#include "../engine/Json.h"

namespace {
using std::wstring;
constexpr wchar_t kAgent[] = L"SoraPlugins/1.2";
constexpr wchar_t kRepoPath[] = L"/repos/Davice2468/ChromaForge/releases/latest";
constexpr wchar_t kMutex[] = L"Local\\SoraPluginsUpdateMonitor";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

wstring localRoot() { wchar_t p[MAX_PATH]{}; DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",p,MAX_PATH); return n && n<MAX_PATH ? wstring(p)+L"\\Sora Plugins" : L""; }
wstring mediaRoot() { wchar_t p[MAX_PATH]{}; DWORD n=GetEnvironmentVariableW(L"ProgramFiles",p,MAX_PATH); return n && n<MAX_PATH ? wstring(p)+L"\\Adobe\\Common\\Plug-ins\\7.0\\MediaCore" : L""; }
wstring componentRoot() { return mediaRoot()+L"\\Sora Plugins\\ChromaForge"; }
wstring selfPath() { wchar_t p[32768]{}; DWORD n=GetModuleFileNameW(nullptr,p,32768); return n && n<32768 ? wstring(p,n) : L""; }
wstring parentOf(const wstring& p) { auto n=p.find_last_of(L"\\/"); return n==wstring::npos?L"":p.substr(0,n); }
wstring quote(const wstring& s) { return L"\""+s+L"\""; }
wstring widen(const std::string& s) { if(s.empty()) return {}; int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0); if(!n)return {}; wstring w(n,L'\0'); MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),w.data(),n); return w; }
void note(const wchar_t* t, UINT type=MB_ICONINFORMATION) { MessageBoxW(nullptr,t,L"Sora Plugins",MB_OK|type); }

struct Version { unsigned a=0,b=0,c=0; };
bool parseVersion(const std::string& s, Version& v) {
    if(s.size()<6 || s.size()>30 || s[0]!='v') return false;
    unsigned x=0,y=0,z=0; int end=0;
    if(std::sscanf(s.c_str(),"v%u.%u.%u%n",&x,&y,&z,&end)!=3 || size_t(end)!=s.size() || x>65535 || y>65535 || z>65535) return false;
    v={x,y,z}; return true;
}
bool newer(const Version& a,const Version& b) { return a.a!=b.a?a.a>b.a:a.b!=b.b?a.b>b.b:a.c>b.c; }
Version installedVersion() {
    Version v{}; wstring p=componentRoot()+L"\\ChromaForge.aex"; DWORD dummy=0, size=GetFileVersionInfoSizeW(p.c_str(),&dummy); if(!size) return v;
    std::vector<char> data(size); if(!GetFileVersionInfoW(p.c_str(),0,size,data.data())) return v;
    VS_FIXEDFILEINFO* info=nullptr; UINT n=0; if(!VerQueryValueW(data.data(),L"\\",reinterpret_cast<void**>(&info),&n) || n<sizeof(*info)) return v;
    v.a=HIWORD(info->dwFileVersionMS); v.b=LOWORD(info->dwFileVersionMS); v.c=HIWORD(info->dwFileVersionLS); return v;
}
std::set<DWORD> afterEffects() {
    std::set<DWORD> ids; HANDLE h=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0); if(h==INVALID_HANDLE_VALUE)return ids;
    PROCESSENTRY32W pe{}; pe.dwSize=sizeof(pe);
    if(Process32FirstW(h,&pe)) do { if(_wcsicmp(pe.szExeFile,L"AfterFX.exe")==0) ids.insert(pe.th32ProcessID); } while(Process32NextW(h,&pe));
    CloseHandle(h); return ids;
}
struct Net { HINTERNET h=nullptr; ~Net(){if(h)WinHttpCloseHandle(h);} };
bool fetch(const wchar_t* host,const wstring& path,std::vector<unsigned char>& output,size_t maxBytes) {
    Net session{WinHttpOpen(kAgent,WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0)}; if(!session.h)return false;
    WinHttpSetTimeouts(session.h,5000,5000,10000,30000);
    DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP; WinHttpSetOption(session.h,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy));
    Net conn{WinHttpConnect(session.h,host,INTERNET_DEFAULT_HTTPS_PORT,0)}; if(!conn.h)return false;
    Net req{WinHttpOpenRequest(conn.h,L"GET",path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE)}; if(!req.h)return false;
    const wchar_t* headers=L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
    if(!WinHttpSendRequest(req.h,headers,(DWORD)-1,WINHTTP_NO_REQUEST_DATA,0,0,0) || !WinHttpReceiveResponse(req.h,nullptr))return false;
    DWORD status=0,len=sizeof(status); if(!WinHttpQueryHeaders(req.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&len,WINHTTP_NO_HEADER_INDEX) || status!=200)return false;
    output.clear(); for(;;) { DWORD avail=0; if(!WinHttpQueryDataAvailable(req.h,&avail))return false; if(!avail)break; if(avail>maxBytes-output.size())return false; size_t pos=output.size(); output.resize(pos+avail); DWORD got=0; if(!WinHttpReadData(req.h,output.data()+pos,avail,&got))return false; output.resize(pos+got); if(!got)break; } return !output.empty();
}
std::string hashBytes(const std::vector<unsigned char>& data) {
    BCRYPT_ALG_HANDLE alg=nullptr; BCRYPT_HASH_HANDLE hash=nullptr; DWORD len=0,n=0; unsigned char digest[32]{}; std::string out;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return out;
    if(BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&len),sizeof(len),&n,0)>=0) { std::vector<unsigned char> obj(len);
        if(BCryptCreateHash(alg,&hash,obj.data(),len,nullptr,0,0)>=0 && BCryptHashData(hash,const_cast<PUCHAR>(data.data()),ULONG(data.size()),0)>=0 && BCryptFinishHash(hash,digest,sizeof(digest),0)>=0) {
            static const char hex[]="0123456789abcdef"; for(auto b:digest){out+=hex[b>>4];out+=hex[b&15];}
        }
        if(hash)BCryptDestroyHash(hash);
    } BCryptCloseAlgorithmProvider(alg,0); return out;
}
struct Release { std::string tag,digest; Version version; };
bool parseRelease(const std::string& raw, Release& r) {
    cf::Json j; std::string error; if(!cf::Json::parse(raw,j,error) || j["draft"].asBool() || j["prerelease"].asBool())return false;
    r.tag=j["tag_name"].asString(); if(!parseVersion(r.tag,r.version))return false;
    auto& assets=j["assets"]; if(!assets.isArray())return false;
    for(size_t i=0;i<assets.size();++i) if(assets.at(i)["name"].asString()=="ChromaForge.aex") {
        std::string d=assets.at(i)["digest"].asString(); if(d.size()!=71 || d.substr(0,7)!="sha256:")return false;
        r.digest=d.substr(7); for(char c:r.digest)if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false; return true;
    } return false;
}
bool readRelease(Release& r) {
    std::vector<unsigned char> raw;
    return fetch(L"api.github.com",kRepoPath,raw,1024*1024) && parseRelease(std::string(raw.begin(),raw.end()),r);
}
bool writeFile(const wstring& path,const std::vector<unsigned char>& data) {
    HANDLE h=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr); if(h==INVALID_HANDLE_VALUE)return false;
    DWORD n=0; bool ok=data.size()<=0xffffffffu && WriteFile(h,data.data(),DWORD(data.size()),&n,nullptr) && n==data.size() && FlushFileBuffers(h); CloseHandle(h); return ok;
}
bool readFile(const wstring& path,std::vector<unsigned char>& data) {
    HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr); if(h==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size{}; if(!GetFileSizeEx(h,&size)||size.QuadPart<=0||size.QuadPart>64*1024*1024){CloseHandle(h);return false;}
    data.resize(size_t(size.QuadPart));DWORD n=0;bool ok=ReadFile(h,data.data(),DWORD(data.size()),&n,nullptr)&&n==data.size();CloseHandle(h);return ok;
}
bool elevate(const wstring& args, bool wait) {
    SHELLEXECUTEINFOW se{}; se.cbSize=sizeof(se); se.fMask=SEE_MASK_NOCLOSEPROCESS; se.lpVerb=L"runas"; wstring path=selfPath(); se.lpFile=path.c_str(); se.lpParameters=args.c_str(); se.nShow=SW_HIDE;
    if(!ShellExecuteExW(&se)||!se.hProcess)return false; bool ok=true; if(wait){WaitForSingleObject(se.hProcess,INFINITE);DWORD code=1; GetExitCodeProcess(se.hProcess,&code);ok=code==0;} CloseHandle(se.hProcess);return ok;
}
void start(const wstring& args) { wstring cmd=quote(selfPath())+L" "+args; STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};if(CreateProcessW(nullptr,cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);} }
void checkForUpdates(bool manual) {
    Release r; if(!readRelease(r)){if(manual)note(L"The update server could not be reached or the release has no verified plugin asset.",MB_ICONWARNING);return;}
    if(!newer(r.version,installedVersion())) { if(manual)note(L"ChromaForge is up to date.");return; }
    wstring message=L"ChromaForge "+widen(r.tag.substr(1))+L" is available.\n\nDownload and install it? After Effects must be closed before installation. If you choose No, Sora Plugins will remind you the next time After Effects starts.";
    if(MessageBoxW(nullptr,message.c_str(),L"Sora Plugins - Update",MB_YESNO|MB_ICONINFORMATION)!=IDYES)return;
    std::vector<unsigned char> data; wstring path=L"/Davice2468/ChromaForge/releases/download/"+widen(r.tag)+L"/ChromaForge.aex";
    if(!fetch(L"github.com",path,data,64*1024*1024) || hashBytes(data)!=r.digest){note(L"The update could not be downloaded or its SHA-256 checksum did not match. Nothing was installed.",MB_ICONERROR);return;}
    wstring root=localRoot(); CreateDirectoryW(root.c_str(),nullptr); wstring file=root+L"\\ChromaForge-update.aex";
    if(!writeFile(file,data)){note(L"The update could not be saved.",MB_ICONERROR);return;}
    if(!afterEffects().empty()) note(L"Save your projects and close all After Effects windows. The update will install after After Effects closes. Approve the following Windows administrator prompt.");
    if(!elevate(L"--apply "+widen(r.digest),false))note(L"Installation was cancelled. You will be reminded next time After Effects starts.",MB_ICONWARNING);
}
int applyUpdate(const wstring& digest) {
    if(digest.size()!=64 || mediaRoot().empty())return 1;
    for(wchar_t c:digest)if(!((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f')))return 1;
    // Revalidate the official release in the elevated process; do not trust a
    // path or digest supplied by an unelevated caller on its own.
    Release release; if(!readRelease(release) || widen(release.digest)!=digest || !newer(release.version,installedVersion())) {
        note(L"The update is no longer available or could not be verified.",MB_ICONERROR); return 1;
    }
    std::vector<unsigned char> data; if(!readFile(localRoot()+L"\\ChromaForge-update.aex",data)||widen(hashBytes(data))!=digest){note(L"The update failed its integrity check.",MB_ICONERROR);return 1;}
    while(!afterEffects().empty())Sleep(1000);
    wstring target=componentRoot()+L"\\ChromaForge.aex", temp=target+L".sora-new";
    if(!writeFile(temp,data) || !MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){DeleteFileW(temp.c_str());note(L"The update could not be installed. Please close After Effects and try again.",MB_ICONERROR);return 1;}
    note(L"ChromaForge was updated. You can reopen After Effects."); return 0;
}
std::set<DWORD> newProcesses(const std::set<DWORD>& seen, const std::set<DWORD>& now) {
    std::set<DWORD> added; for(DWORD pid:now) if(!seen.count(pid)) added.insert(pid); return added;
}
void watch() {
    HANDLE mutex=CreateMutexW(nullptr,TRUE,kMutex); if(!mutex||GetLastError()==ERROR_ALREADY_EXISTS){if(mutex)CloseHandle(mutex);return;}
    std::set<DWORD> seen; for(;;){auto now=afterEffects(); for(DWORD pid:newProcesses(seen,now)) { (void)pid; start(L"--check"); } seen=now; Sleep(2000);}
}
int installAdmin(const wstring& source) {
    namespace fs = std::filesystem;
    if(mediaRoot().empty() || !afterEffects().empty()) return 1;
    const fs::path package = fs::path(source) / L"Sora Plugins" / L"ChromaForge";
    const fs::path destination = componentRoot();
    const fs::path legacy = fs::path(mediaRoot()) / L"ChromaForge.aex";
    const fs::path backup = legacy.wstring() + L".standalone-backup";
    const fs::path target = destination / L"ChromaForge.aex";
    const fs::path staged = target.wstring() + L".sora-new";
    const fs::path presets = destination / L"Presets";
    const fs::path legacyPresets = legacy.parent_path() / L"ChromaForge" / L"Presets";
    std::error_code error;
    fs::create_directories(presets, error);
    if(error) return 1;
    for(const auto& folder : {legacyPresets, package / L"Presets"}) {
        const bool present = fs::exists(folder, error);
        if(error) return 1;
        if(present) {
            fs::copy(folder, presets, fs::copy_options::recursive | fs::copy_options::skip_existing, error);
            if(error) return 1;
        }
    }
    if(!CopyFileW((package / L"ChromaForge.aex").c_str(), staged.c_str(), FALSE)) return 1;
    const bool hadStandalone = fs::exists(legacy, error);
    if(error || (hadStandalone && !MoveFileExW(legacy.c_str(), backup.c_str(), MOVEFILE_WRITE_THROUGH))) {
        DeleteFileW(staged.c_str());
        return 1;
    }
    if(!MoveFileExW(staged.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        if(hadStandalone) MoveFileExW(backup.c_str(), legacy.c_str(), MOVEFILE_WRITE_THROUGH);
        DeleteFileW(staged.c_str());
        return 1;
    }
    return 0;
}
void createStartMenuShortcut(const wstring& target) {
    wchar_t programs[MAX_PATH]{};
    if(FAILED(SHGetFolderPathW(nullptr,CSIDL_PROGRAMS,nullptr,SHGFP_TYPE_CURRENT,programs)))return;
    wstring dir=wstring(programs)+L"\\Sora Plugins"; CreateDirectoryW(dir.c_str(),nullptr);
    HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    IShellLinkW* link=nullptr;
    if(SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_IShellLinkW,reinterpret_cast<void**>(&link)))) {
        link->SetPath(target.c_str()); link->SetDescription(L"Check for Sora Plugins updates");
        IPersistFile* file=nullptr;
        if(SUCCEEDED(link->QueryInterface(IID_IPersistFile,reinterpret_cast<void**>(&file)))) { file->Save((dir+L"\\Sora Plugins.lnk").c_str(),TRUE); file->Release(); }
        link->Release();
    }
    if(SUCCEEDED(init))CoUninitialize();
}
void setup() {
    if(MessageBoxW(nullptr,L"Install ChromaForge and Sora Plugins? Sora Plugins runs in the background and checks for updates when After Effects starts.\n\nPlease save your work and close After Effects first.",L"Sora Plugins",MB_YESNO|MB_ICONQUESTION)!=IDYES)return;
    if(!afterEffects().empty()){note(L"Please close After Effects and run the installer again.",MB_ICONWARNING);return;}
    wstring src=parentOf(selfPath()), root=localRoot(); if(root.empty()||mediaRoot().empty()||!CreateDirectoryW(root.c_str(),nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS){note(L"Could not create the Sora Plugins folder.",MB_ICONERROR);return;}
    if(!elevate(L"--install-admin "+quote(src),true)){note(L"Installation was cancelled or failed.",MB_ICONERROR);return;}
    wstring dst=root+L"\\SoraPlugins.exe"; if(_wcsicmp(selfPath().c_str(),dst.c_str())!=0 && !CopyFileW(selfPath().c_str(),dst.c_str(),FALSE)){note(L"ChromaForge was installed, but Sora Plugins could not be installed.",MB_ICONWARNING);return;}
    HKEY key{}; if(RegCreateKeyExW(HKEY_CURRENT_USER,kRunKey,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS){note(L"ChromaForge was installed, but automatic update checks could not be enabled.",MB_ICONWARNING);return;}
    wstring value=quote(dst)+L" --watch"; LONG rc=RegSetValueExW(key,L"Sora Plugins",0,REG_SZ,reinterpret_cast<const BYTE*>(value.c_str()),DWORD((value.size()+1)*sizeof(wchar_t))); RegCloseKey(key);
    if(rc!=ERROR_SUCCESS){note(L"ChromaForge was installed, but automatic update checks could not be enabled.",MB_ICONWARNING);return;}
    createStartMenuShortcut(dst);
    SHELLEXECUTEINFOW se{};se.cbSize=sizeof(se);se.lpFile=dst.c_str();se.lpParameters=L"--watch";se.nShow=SW_HIDE;ShellExecuteExW(&se);
    note(L"Sora Plugins and ChromaForge are installed. You can now open After Effects.");
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    int argc=0; LPWSTR* argv=CommandLineToArgvW(GetCommandLineW(),&argc); if(!argv)return 1;
    int result=0;
    if(argc>1 && wcscmp(argv[1],L"--selftest")==0) {
        Version a{},b{}; const std::vector<unsigned char> abc={'a','b','c'};
        const std::string digest="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        Release good{},bad{};
        const std::string release="{\"tag_name\":\"v1.2.0\",\"assets\":[{\"name\":\"ChromaForge.aex\",\"digest\":\"sha256:"+digest+"\"}]}";
        const std::string draft="{\"tag_name\":\"v1.2.0\",\"draft\":true,\"assets\":[{\"name\":\"ChromaForge.aex\",\"digest\":\"sha256:"+digest+"\"}]}";
        result=!(parseVersion("v1.2.0",a) && parseVersion("v1.1.99",b) && newer(a,b) &&
                 !parseVersion("v1.2.0-rc1",b) && !parseVersion("v1.2.0/evil",b) &&
                 hashBytes(abc)==digest && parseRelease(release,good) && good.digest==digest && !parseRelease(draft,bad) &&
                 newProcesses({}, {42}).count(42)==1 && newProcesses({42},{42}).empty() &&
                 newProcesses({42},{43}).count(43)==1);
    }
    else if(argc>1 && wcscmp(argv[1],L"--probe")==0) {
        std::vector<unsigned char> raw; cf::Json j; std::string err; Version v{};
        result=!(fetch(L"api.github.com",kRepoPath,raw,1024*1024) && cf::Json::parse(std::string(raw.begin(),raw.end()),j,err) && parseVersion(j["tag_name"].asString(),v));
    }
    else if(argc>1 && wcscmp(argv[1],L"--probe-release")==0) {
        Release r; result=readRelease(r)?0:1;
    }
    else if(argc>1 && wcscmp(argv[1],L"--probe-download")==0) {
        Release r; std::vector<unsigned char> data;
        result=!(readRelease(r) && fetch(L"github.com", L"/Davice2468/ChromaForge/releases/download/"+widen(r.tag)+L"/ChromaForge.aex", data, 64*1024*1024) && hashBytes(data)==r.digest);
    }
    else if(argc>1 && wcscmp(argv[1],L"--watch")==0)watch();
    else if(argc>1 && wcscmp(argv[1],L"--check")==0)checkForUpdates(false);
    else if(argc>2 && wcscmp(argv[1],L"--apply")==0)result=applyUpdate(argv[2]);
    else if(argc>2 && wcscmp(argv[1],L"--install-admin")==0)result=installAdmin(argv[2]);
    else if(_wcsicmp(parentOf(selfPath()).c_str(),localRoot().c_str())==0)checkForUpdates(true);
    else setup();
    LocalFree(argv); return result;
}
