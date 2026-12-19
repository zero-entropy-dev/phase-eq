#pragma once
#include <shellapi.h>
#include <shlobj.h>
#include <knownfolders.h>

// The engine and its setup script travel inside the program. Windows installs the app
// for one person without asking. Only the engine needs permission, and only once.
namespace phase {
enum { EngineResource=10, ScriptResource=11 };
struct Part { const BYTE* data; DWORD size; };
inline Part part(int id) {
    HRSRC found=FindResourceW(nullptr,MAKEINTRESOURCEW(id),MAKEINTRESOURCEW(10)); // RT_RCDATA
    HGLOBAL held=found?LoadResource(nullptr,found):nullptr;
    return {held?(const BYTE*)LockResource(held):nullptr,held?SizeofResource(nullptr,found):0};
}
inline bool sameFile(const wchar_t* path,Part with) {
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    bool same=with.size && GetFileSize(file,nullptr)==with.size;
    BYTE data[4096];
    for(DWORD at=0,got=0;same && at<with.size;at+=got)
        same=ReadFile(file,data,sizeof data,&got,nullptr) && got && at+got<=with.size && !memcmp(data,with.data+at,got);
    CloseHandle(file);
    return same;
}
// Both files in a folder of their own, gone again afterwards.
struct Kit {
    wchar_t folder[MAX_PATH]=L"",script[MAX_PATH+16]=L"",engine[MAX_PATH+16]=L"";
    static bool put(const wchar_t* path,Part from) {
        if(!from.size)return false;
        HANDLE file=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr);
        if(file==INVALID_HANDLE_VALUE)return false;
        DWORD put=0;
        const bool ok=WriteFile(file,from.data,from.size,&put,nullptr) && put==from.size;
        CloseHandle(file);
        return ok;
    }
    bool open(const wchar_t* where) {
        if(wcslen(where)>=MAX_PATH || (!CreateDirectoryW(where,nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS))return false;
        wcscpy(folder,where);
        swprintf(script,MAX_PATH+16,L"%ls\\Attach.ps1",where);
        swprintf(engine,MAX_PATH+16,L"%ls\\PhaseAudio.dll",where);
        return put(script,part(ScriptResource)) && put(engine,part(EngineResource));
    }
    bool openTemporary() {
        wchar_t temp[MAX_PATH],where[MAX_PATH+48];
        const DWORD n=GetTempPathW(MAX_PATH,temp);
        if(!n || n>=MAX_PATH-40)return false;
        swprintf(where,MAX_PATH+48,L"%lsPhaseEQ-%lu-%lu",temp,GetCurrentProcessId(),GetTickCount());
        return open(where);
    }
    ~Kit(){if(folder[0]){DeleteFileW(script);DeleteFileW(engine);RemoveDirectoryW(folder);}}
};

inline void powershell(wchar_t (&path)[MAX_PATH]) {
    GetSystemDirectoryW(path,MAX_PATH-60);
    wcscat(path,L"\\WindowsPowerShell\\v1.0\\powershell.exe");
}
// {xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx} and nothing else ever reaches a command line.
inline bool isGuid(const wchar_t* s) {
    if(!s || wcslen(s)!=38 || s[0]!=L'{' || s[37]!=L'}')return false;
    for(int i=1;i<37;++i)if(i==9 || i==14 || i==19 || i==24?s[i]!=L'-':!(s[i]<128 && iswxdigit(s[i])))return false;
    return true;
}
// Runs a hidden command and waits. What it prints goes to a pipe or file.
inline bool run(wchar_t* command,HANDLE output,PROCESS_INFORMATION& process) {
    wchar_t shell[MAX_PATH];
    powershell(shell);
    // Started from PowerShell 7, the older one would inherit modules it can't load.
    SetEnvironmentVariableW(L"PSModulePath",nullptr);
    STARTUPINFOW start={};
    start.cb=sizeof start;start.dwFlags=STARTF_USESTDHANDLES;start.hStdOutput=start.hStdError=output;
    return CreateProcessW(shell,command,nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&start,&process);
}
constexpr DWORD Declined=~0u;
inline DWORD elevate(const wchar_t* file,const wchar_t* arguments) {
    SHELLEXECUTEINFOW ask={};
    ask.cbSize=sizeof ask;ask.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;
    ask.lpVerb=L"runas";ask.lpFile=file;ask.lpParameters=arguments;ask.nShow=SW_HIDE;
    if(!ShellExecuteExW(&ask) || !ask.hProcess)return Declined;
    DWORD code=1;
    WaitForSingleObject(ask.hProcess,INFINITE);
    GetExitCodeProcess(ask.hProcess,&code);
    CloseHandle(ask.hProcess);
    return code==Declined?1:code;
}
// The half that runs after Windows has asked. The script and engine are written where
// only administrators can, so nothing can swap them on the way.
inline int setUp(const wchar_t* id,bool allow) {
    if(!isGuid(id))return 2;
    wchar_t* programs=nullptr;
    wchar_t* data=nullptr;
    wchar_t where[MAX_PATH],notes[MAX_PATH+16],command[2048];
    const bool known=SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFiles,0,nullptr,&programs)) &&
        SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramData,0,nullptr,&data)) && wcslen(programs)<200 && wcslen(data)<200;
    if(known) {
        // The person's own environment must not choose where an administrator writes.
        SetEnvironmentVariableW(L"ProgramFiles",programs);SetEnvironmentVariableW(L"ProgramData",data);
        swprintf(where,MAX_PATH,L"%ls\\Phase EQ Setup",programs);
        swprintf(notes,MAX_PATH+16,L"%ls\\setup.log",where);
    }
    CoTaskMemFree(programs);CoTaskMemFree(data);
    Kit kit;
    if(!known || !kit.open(where))return 2;
    SetEnvironmentVariableW(L"TEMP",where);SetEnvironmentVariableW(L"TMP",where);
    SECURITY_ATTRIBUTES inherit={sizeof inherit,nullptr,TRUE};
    HANDLE log=CreateFileW(notes,GENERIC_WRITE,FILE_SHARE_READ,&inherit,CREATE_ALWAYS,0,nullptr);
    swprintf(command,2048,L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%ls\" -Stage Setup -Endpoint %ls -Engine \"%ls\" -RestartAudio%ls",
        kit.script,id,kit.engine,allow?L" -AllowUnsigned":L"");
    PROCESS_INFORMATION p={};
    DWORD code=1;
    if(run(command,log==INVALID_HANDLE_VALUE?nullptr:log,p)) {
        WaitForSingleObject(p.hProcess,INFINITE);
        GetExitCodeProcess(p.hProcess,&code);
        CloseHandle(p.hThread);CloseHandle(p.hProcess);
    }
    if(log!=INVALID_HANDLE_VALUE)CloseHandle(log);
    if(!code)DeleteFileW(notes); // Only a failure leaves something to read.
    return int(code);
}
}
