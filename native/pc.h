#pragma once
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <propsys.h>
#include <devicetopology.h>
#include <powrprof.h>
#include <winhttp.h>
#include "editor.h"
#include "setup.h"

// The real PC behind phase::System. Every call opens what it needs afresh, so sleep,
// a restart of Windows audio or an undo can never leave a stale handle.
namespace phase {
// Not in the compiler's headers. The order of the methods is the contract.
struct IEffectStores: IUnknown { // IAudioSystemEffectsPropertyStore, mmdeviceapi.h
    virtual HRESULT STDMETHODCALLTYPE OpenDefaultPropertyStore(DWORD access,IPropertyStore** store)=0;
    virtual HRESULT STDMETHODCALLTYPE OpenUserPropertyStore(DWORD access,IPropertyStore** store)=0;
};
// Undocumented. Windows has no public way to choose the playback device, so audio
// switchers share this one. The ten methods before the last only hold its place.
struct IPolicyConfig: IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Unused0()=0;
    virtual HRESULT STDMETHODCALLTYPE Unused1()=0;
    virtual HRESULT STDMETHODCALLTYPE Unused2()=0;
    virtual HRESULT STDMETHODCALLTYPE Unused3()=0;
    virtual HRESULT STDMETHODCALLTYPE Unused4()=0;
    virtual HRESULT STDMETHODCALLTYPE Unused5()=0;
    virtual HRESULT STDMETHODCALLTYPE Unused6()=0;
    virtual HRESULT STDMETHODCALLTYPE Unused7()=0;
    virtual HRESULT STDMETHODCALLTYPE Unused8()=0;
    virtual HRESULT STDMETHODCALLTYPE Unused9()=0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(const wchar_t* id,ERole role)=0;
};
constexpr GUID EffectId={0xd1407ea2,0x6804,0x4a65,{0x99,0xa5,0x47,0xed,0x1b,0x24,0x88,0xbc}};
constexpr GUID StoresId={0x302ae7f9,0xd7e0,0x43e4,{0x97,0x1b,0x1f,0x82,0x93,0x61,0x3d,0x2a}};
constexpr GUID PolicyClass={0x870af99c,0x171d,0x4f9e,{0xaf,0x0d,0xe6,0x3d,0xf4,0x0c,0x2b,0xc9}};
constexpr GUID PolicyId={0xf8679f50,0x850a,0x41cf,{0x9c,0x72,0x43,0x0f,0x29,0x02,0x90,0xc8}};
constexpr GUID EnumeratorClass={0xbcde0395,0xe52f,0x467c,{0x8e,0x3d,0xc4,0x57,0x92,0x91,0x69,0x2e}};
constexpr PROPERTYKEY SoundKey={EffectId,2};
constexpr PROPERTYKEY FriendlyName={{0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}},14};

template<class T> struct Com {
    T* p=nullptr;
    Com()=default;
    Com(const Com&)=delete;
    Com& operator=(const Com&)=delete;
    ~Com(){if(p)p->Release();}
    T* operator->() const {return p;}
    T** operator&(){return &p;}
    explicit operator bool() const {return p!=nullptr;}
};

// "Headphones (WH-1000XM3)" helps. "Speakers (High Definition Audio Device)" does not.
inline void shortName(wchar_t* name) {
    wchar_t* open=wcsstr(name,L" (");
    const size_t n=wcslen(name);
    if(!open || open==name || name[n-1]!=L')')return;
    const auto letter=[](wchar_t c){return iswalnum(c) || c==L'_';};
    for(wchar_t* audio=open+2;(audio=wcsstr(audio,L"Audio"));audio+=5) {
        if(letter(audio[-1]) || letter(audio[5]))continue;
        static const wchar_t* const ends[]={L"Device)",L"Adapter)",L"Controller)"};
        for(const wchar_t* end:ends) {
            const size_t m=wcslen(end);
            if(n>m && name+n-m>=audio+5 && !wcscmp(name+n-m,end) && !letter(name[n-m-1])){*open=0;return;}
        }
    }
}
// "Speakers (StormBox)" becomes "StormBox". A name someone chose in Windows stays whole.
inline void productName(wchar_t* name) {
    const size_t n=wcslen(name);
    static const wchar_t* const kinds[]={L"Speakers (",L"Headphones (",L"Headset ("};
    for(const wchar_t* kind:kinds) {
        const size_t m=wcslen(kind);
        if(n<m+2 || wcsncmp(name,kind,m) || name[n-1]!=L')')continue;
        name[n-1]=0;
        memmove(name,name+m,(n-m)*sizeof *name);
        return;
    }
}
// Whether two full names are one device. On another USB port, "Speakers (Box)" becomes "Speakers (2- Box)".
inline bool sameDevice(const wchar_t* a,const wchar_t* b) {
    const auto inner=[](const wchar_t* s) {
        const wchar_t* open=wcsstr(s,L" (");
        if(!open)return (const wchar_t*)nullptr;
        const wchar_t *from=open+2,*p=from;
        while(*p>=L'0' && *p<=L'9')++p;
        return p>from && p[0]==L'-' && p[1]==L' '?p+2:from;
    };
    const wchar_t *x=inner(a),*y=inner(b);
    if(!x || !y)return false; // Too little to go on, such as "Speakers".
    const wchar_t *i=wcsstr(a,L" ("),*j=wcsstr(b,L" (");
    return i-a==j-b && !_wcsnicmp(a,b,size_t(i-a)) && !_wcsicmp(x,y);
}

class Windows final: public System {
public:
    bool on(const wchar_t* id) override {
        wchar_t path[320],value[64];
        if(!id || wcsncmp(id,L"{0.0.0.00000000}.",17))return false;
        swprintf(path,320,L"%ls%ls\\FxProperties",Render,id+17);
        return text(path,L"{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},5",value) && !_wcsicmp(value,Effect);
    }
    bool playing(wchar_t (&id)[IdMax]) override {
        Com<IMMDeviceEnumerator> all;
        Com<IMMDevice> device;
        id[0]=0;
        return enumerator(&all) && SUCCEEDED(all->GetDefaultAudioEndpoint(eRender,eMultimedia,&device)) && idOf(device.p,id);
    }
    void label(const wchar_t* id,wchar_t (&name)[TextMax]) override {
        Com<IMMDevice> device;
        if(get(id,&device)){nameOf(device.p,id,name);plainName(device.p,name);}
        else {kind(id,name);shortName(name);}
    }
    bool read(const wchar_t* id,BYTE (&data)[BytesMax],unsigned& size) override {
        Com<IPropertyStore> store;
        size=0;
        if(!open(id,STGM_READ,&store))return false;
        PROPVARIANT value={};
        bool ok=SUCCEEDED(store->GetValue(SoundKey,&value));
        if(ok && value.vt!=VT_EMPTY) {
            ok=value.vt==VT_BLOB && value.blob.pBlobData && value.blob.cbSize>=16 && value.blob.cbSize<=BytesMax;
            if(ok){size=value.blob.cbSize;memcpy(data,value.blob.pBlobData,size);}
        }
        PropVariantClear(&value);
        return ok;
    }
    bool write(const wchar_t* id,const BYTE* data,unsigned size) override {
        Com<IPropertyStore> store;
        if(!open(id,STGM_READWRITE,&store))return false;
        PROPVARIANT value={};
        value.vt=VT_BLOB;value.blob.cbSize=size;value.blob.pBlobData=(BYTE*)data;
        return SUCCEEDED(store->SetValue(SoundKey,value)) && SUCCEEDED(store->Commit());
    }
    unsigned report(BYTE* data,unsigned room) override {
        wchar_t path[MAX_PATH+8];
        if(!engine(path))return ~0u;
        wcscat(path,L".now");
        HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
        if(file==INVALID_HANDLE_VALUE)return ~0u;
        DWORD got=0;
        const bool ok=ReadFile(file,data,room,&got,nullptr);
        CloseHandle(file);
        return ok?got:~0u;
    }
    // The engine can't report its own crash. Its process going away does.
    bool alive(DWORD process) override {
        HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,process);
        if(!p)return GetLastError()==ERROR_ACCESS_DENIED;
        wchar_t path[MAX_PATH];
        DWORD n=MAX_PATH,code=0;
        const bool named=QueryFullProcessImageNameW(p,0,path,&n);
        const bool running=GetExitCodeProcess(p,&code) && code==STILL_ACTIVE;
        CloseHandle(p);
        const wchar_t* file=named?wcsrchr(path,L'\\'):nullptr;
        return running && (!file || !_wcsicmp(file+1,L"audiodg.exe"));
    }
    // Ask which apps are playing. The level meter lagged behind the sound, so it can't answer.
    bool sounding(const wchar_t* id) override {
        Com<IMMDevice> device;
        Com<IAudioSessionManager2> manager;
        Com<IAudioSessionEnumerator> sessions;
        int n=0;
        if(!get(id,&device) || FAILED(device->Activate(__uuidof(IAudioSessionManager2),CLSCTX_ALL,nullptr,(void**)&manager)) ||
            FAILED(manager->GetSessionEnumerator(&sessions)) || FAILED(sessions->GetCount(&n)))return false;
        while(n-->0) {
            Com<IAudioSessionControl> session;
            AudioSessionState state;
            if(SUCCEEDED(sessions->GetSession(n,&session)) && SUCCEEDED(session->GetState(&state)) && state==AudioSessionStateActive)return true;
        }
        return false;
    }
    bool list(Devices& found) override {
        Com<IMMDeviceEnumerator> all;
        Com<IMMDeviceCollection> devices;
        UINT n=0;
        found.count=0;
        if(!enumerator(&all) || FAILED(all->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&devices)) || FAILED(devices->GetCount(&n)))return false;
        wchar_t full[32][TextMax],now[IdMax];
        for(UINT i=0;i<n && found.count<32;++i) {
            Com<IMMDevice> device;
            Device& d=found.list[found.count];
            if(FAILED(devices->Item(i,&device)) || !idOf(device.p,d.id))continue;
            nameOf(device.p,d.id,full[found.count]);
            copy(d.name,full[found.count]);plainName(device.p,d.name);
            d.away=false;++found.count;
        }
        // Two devices with the same short name keep the long ones, to tell them apart.
        bool twins[32]={};
        for(unsigned i=0;i<found.count;++i)for(unsigned j=0;j<found.count;++j)twins[i]|=i!=j && !wcscmp(found.list[i].name,found.list[j].name);
        for(unsigned i=0;i<found.count;++i)if(twins[i])copy(found.list[i].name,full[i]);
        playing(now);
        for(unsigned i=0;i<found.count;++i)found.list[i].playing=!wcscmp(found.list[i].id,now);
        const auto before=[&](const Device& a,const Device& b){
            const bool x=!wcscmp(a.id,now),y=!wcscmp(b.id,now);
            return x!=y?x:_wcsicmp(a.name,b.name)<0;
        };
        const auto sort=[&](unsigned first) {
            for(unsigned i=first+1;i<found.count;++i)for(unsigned j=i;j>first && before(found.list[j],found.list[j-1]);--j) {
                const Device t=found.list[j];found.list[j]=found.list[j-1];found.list[j-1]=t;
            }
        };
        sort(0);
        // Then those that are switched off or unplugged but have Phase.
        const unsigned here=found.count;
        Com<IMMDeviceCollection> gone;
        if(SUCCEEDED(all->EnumAudioEndpoints(eRender,DEVICE_STATE_NOTPRESENT|DEVICE_STATE_UNPLUGGED,&gone)) && SUCCEEDED(gone->GetCount(&n)))
            for(UINT i=0;i<n && found.count<sizeof found.list/sizeof *found.list;++i) {
                Com<IMMDevice> device;
                Device& d=found.list[found.count];
                if(FAILED(gone->Item(i,&device)) || !idOf(device.p,d.id) || !on(d.id))continue;
                nameOf(device.p,d.id,d.name);plainName(device.p,d.name);
                d.away=true;d.playing=false;++found.count;
            }
        sort(here);
        return true;
    }
    // Only ones that aren't connected. Two of the same thing side by side are two devices.
    void former(const wchar_t* id,Devices& found) override {
        Com<IMMDeviceEnumerator> all;
        Com<IMMDeviceCollection> gone;
        Com<IMMDevice> mine;
        UINT n=0;
        wchar_t name[TextMax];
        found.count=0;
        if(!get(id,&mine) || !enumerator(&all) || FAILED(all->EnumAudioEndpoints(eRender,DEVICE_STATE_NOTPRESENT|DEVICE_STATE_UNPLUGGED,&gone)) ||
            FAILED(gone->GetCount(&n)))return;
        nameOf(mine.p,id,name);
        for(UINT i=0;i<n && found.count<sizeof found.list/sizeof *found.list;++i) {
            Com<IMMDevice> device;
            Device& d=found.list[found.count];
            if(FAILED(gone->Item(i,&device)) || !idOf(device.p,d.id) || !wcscmp(d.id,id))continue;
            nameOf(device.p,d.id,d.name);
            d.away=true;d.playing=false;
            if(sameDevice(name,d.name))++found.count;
        }
    }
    // The device for calls is left alone. Believe Windows' answer, not the undocumented call.
    bool play(const wchar_t* id) override {
        Com<IPolicyConfig> policy;
        if(FAILED(CoCreateInstance(PolicyClass,nullptr,CLSCTX_ALL,PolicyId,(void**)&policy)) ||
            FAILED(policy->SetDefaultEndpoint(id,eConsole)) || FAILED(policy->SetDefaultEndpoint(id,eMultimedia)))return false;
        for(int i=0;i<20;++i) {
            wchar_t now[IdMax];
            if(playing(now) && !wcscmp(now,id))return true;
            Sleep(50);
        }
        return false;
    }
    bool removable() override {wchar_t path[MAX_PATH+16];return script(path,false);}
    bool accepts() override {
        DWORD value=0,size=sizeof value;
        return RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Audio",L"DisableProtectedAudioDG",
            RRF_RT_REG_DWORD,nullptr,&value,&size)==ERROR_SUCCESS && value==1;
    }
    // The script beside the engine does the removing, so a fix there must arrive too.
    bool stale() override {
        wchar_t path[MAX_PATH],beside[MAX_PATH+16];
        return engine(path) && (!sameFile(path,part(EngineResource)) || !script(beside,false) || !sameFile(beside,part(ScriptResource)));
    }
    // Reads the public list of releases. Sends nothing about the person, the PC or this version.
    bool newest(Version& v) override {
        constexpr DWORD Room=512*1024;
        char* feed=(char*)malloc(Room+1);
        DWORD size=0,code=0,wide=sizeof code;
        bool whole=false;
        HINTERNET web=WinHttpOpen(L"Phase EQ",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0),site=nullptr,page=nullptr;
        if(web)WinHttpSetTimeouts(web,4000,4000,4000,4000);
        if(web)site=WinHttpConnect(web,L"github.com",INTERNET_DEFAULT_HTTPS_PORT,0);
        if(site)page=WinHttpOpenRequest(site,L"GET",L"/zero-entropy-dev/phase-eq/releases.atom",nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE);
        if(feed && page && WinHttpSendRequest(page,nullptr,0,nullptr,0,0,0) && WinHttpReceiveResponse(page,nullptr) &&
            WinHttpQueryHeaders(page,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&code,&wide,nullptr) && code==200) {
            // Newest first, so a list too long to hold still starts with what matters.
            for(DWORD got=0;(whole=WinHttpReadData(page,feed+size,Room-size,&got)) && got && size<Room;)size+=got;
        }
        if(page)WinHttpCloseHandle(page);
        if(site)WinHttpCloseHandle(site);
        if(web)WinHttpCloseHandle(web);
        if(feed)feed[size]=0;
        const bool found=whole && newestIn(feed,v);
        free(feed);
        return found;
    }
    // Always this address, never one that came from the internet.
    bool visit() override {
        return INT_PTR(ShellExecuteW(nullptr,L"open",L"https://github.com/zero-entropy-dev/phase-eq/releases",nullptr,nullptr,SW_SHOWNORMAL))>32;
    }
    // Ask before anyone sees a permission prompt. This only reads.
    bool refusal(const wchar_t* id,wchar_t (&why)[TextMax]) override {
        wchar_t path[MAX_PATH+16],command[4096],extra[2*MAX_PATH+64]=L"";
        Kit kit;
        copy(why,L"Couldn’t check this device.");
        if(wcslen(id)<17 || !isGuid(id+17))return true;
        if(!script(path,true) || !accepts()) {
            // Not set up yet, so ask the copy that came with this app. Consent comes next.
            if(!kit.openTemporary())return true;
            wchar_t inner[2*MAX_PATH+32];
            wcscpy(path,kit.script);
            quote(kit.engine,inner);
            swprintf(extra,2*MAX_PATH+64,L" -Engine '%ls' -AllowUnsigned",inner);
        }
        wchar_t quoted[2*MAX_PATH+32];
        quote(path,quoted);
        swprintf(command,4096,L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"[Console]::OutputEncoding=[Text.Encoding]::UTF8;"
            L"try{$null=& '%ls' -Stage Plan -Endpoint '%ls'%ls}catch{$_.Exception.Message;exit 3}\"",quoted,id+17,extra);
        SECURITY_ATTRIBUTES inherit={sizeof inherit,nullptr,TRUE};
        HANDLE from=nullptr,to=nullptr;
        if(!CreatePipe(&from,&to,&inherit,0))return true;
        SetHandleInformation(from,HANDLE_FLAG_INHERIT,0);
        PROCESS_INFORMATION process={};
        const bool started=run(command,to,process);
        CloseHandle(to);
        char said[1024];
        DWORD used=0,got=0,code=1;
        char spill[256];
        while(started && ReadFile(from,used<sizeof said-1?said+used:spill,used<sizeof said-1?DWORD(sizeof said-1-used):DWORD(sizeof spill),&got,nullptr) && got)
            if(used<sizeof said-1)used+=got;
        CloseHandle(from);
        if(started){WaitForSingleObject(process.hProcess,INFINITE);GetExitCodeProcess(process.hProcess,&code);CloseHandle(process.hThread);CloseHandle(process.hProcess);}
        while(used && (said[used-1]=='\r' || said[used-1]=='\n' || said[used-1]==' '))--used;
        if(code==3 && used) {
            const int m=MultiByteToWideChar(CP_UTF8,0,said,int(used),why,TextMax-1);
            why[m]=0;
            if(!m)copy(why,L"Phase can’t be used on this device.");
        }
        return code!=0;
    }
    // The copy beside the engine does this where it can: only administrators can change it.
    // For a first setup, a newer engine or the Windows setting, this program runs its own.
    bool add(const wchar_t* id,bool allow) override {
        wchar_t path[MAX_PATH+16],arguments[256];
        if(wcslen(id)<17 || !isGuid(id+17))return false;
        if(script(path,true) && accepts() && !stale()) {
            swprintf(arguments,256,L"-Stage Add -Endpoint %ls -RestartAudio",id+17);
            return elevateScript(path,arguments)!=Declined;
        }
        if(!GetModuleFileNameW(nullptr,path,MAX_PATH))return false;
        swprintf(arguments,256,L"--setup %ls%ls",id+17,allow?L" --allow-unsigned":L"");
        return elevate(path,arguments)!=Declined;
    }
    int restore() override {return undo(false);}
    int undo(bool forget) {
        wchar_t path[MAX_PATH+16];
        if(!script(path,false))return 2;
        const DWORD code=elevateScript(path,forget && script(path,true,"$Forget")?L"-Stage Undo -RestartAudio -Forget":L"-Stage Undo -RestartAudio");
        return code==Declined?1:code?2:0;
    }
    static bool installed() {wchar_t path[MAX_PATH];return engine(path);}
private:
    template<size_t N> static void quote(const wchar_t* from,wchar_t (&to)[N]) {
        size_t n=0;
        for(;*from && n<N-2;++from){to[n++]=*from;if(*from==L'\'')to[n++]=*from;}
        to[n]=0;
    }
    static constexpr const wchar_t* Effect=L"{D1407EA2-6804-4A65-99A5-47ED1B2488BC}";
    static constexpr const wchar_t* Render=L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Render\\";

    template<size_t N> static bool text(const wchar_t* key,const wchar_t* name,wchar_t (&out)[N]) {
        DWORD size=sizeof out;
        out[0]=0;
        return RegGetValueW(HKEY_LOCAL_MACHINE,key,name,RRF_RT_REG_SZ,nullptr,out,&size)==ERROR_SUCCESS && out[0];
    }
    template<size_t N> static bool engine(wchar_t (&path)[N]) {
        return text(L"SOFTWARE\\Classes\\CLSID\\{D1407EA2-6804-4A65-99A5-47ED1B2488BC}\\InprocServer32",nullptr,path) && wcslen(path)<MAX_PATH;
    }
    // Kept beside the engine, where only administrators can change it. Older ones can't add devices.
    static bool script(wchar_t (&path)[MAX_PATH+16],bool adds,const char* needs="'Add'") {
        if(!engine(path))return false;
        wchar_t* slash=wcsrchr(path,L'\\');
        if(!slash)return false;
        wcscpy(slash+1,L"Attach.ps1");
        HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(file==INVALID_HANDLE_VALUE)return false;
        const DWORD size=GetFileSize(file,nullptr);
        char* all=size<(1<<20)?(char*)malloc(size+1):nullptr;
        DWORD got=0;
        const bool ok=all && ReadFile(file,all,size,&got,nullptr);
        CloseHandle(file);
        if(ok)all[got]=0;
        const bool found=ok && (!adds || strstr(all,needs));
        free(all);
        return found;
    }
    static DWORD elevateScript(const wchar_t* file,const wchar_t* arguments) {
        wchar_t shell[MAX_PATH],all[1024];
        powershell(shell);
        swprintf(all,1024,L"-NoProfile -ExecutionPolicy Bypass -File \"%ls\" %ls",file,arguments);
        return elevate(shell,all);
    }
    static bool enumerator(IMMDeviceEnumerator** all) {
        return SUCCEEDED(CoCreateInstance(EnumeratorClass,nullptr,CLSCTX_ALL,__uuidof(IMMDeviceEnumerator),(void**)all));
    }
    static bool get(const wchar_t* id,IMMDevice** device) {
        Com<IMMDeviceEnumerator> all;
        return enumerator(&all) && SUCCEEDED(all->GetDevice(id,device));
    }
    static bool idOf(IMMDevice* device,wchar_t (&id)[IdMax]) {
        wchar_t* s=nullptr;
        if(FAILED(device->GetId(&s)) || !s)return false;
        const bool fits=wcslen(s)<IdMax;
        copy(id,s);
        CoTaskMemFree(s);
        return fits;
    }
    // The stored adapter name of Bluetooth headphones can be the laptop's own sound chip.
    static void nameOf(IMMDevice* device,const wchar_t* id,wchar_t (&name)[TextMax]) {
        Com<IPropertyStore> store;
        PROPVARIANT value={};
        name[0]=0;
        if(SUCCEEDED(device->OpenPropertyStore(STGM_READ,&store)) && SUCCEEDED(store->GetValue(FriendlyName,&value)) && value.vt==VT_LPWSTR)
            copy(name,value.pwszVal);
        PropVariantClear(&value);
        if(!name[0])kind(id,name);
    }
    // The name to show. It says which speakers are the laptop's own and which are something else.
    static void plainName(IMMDevice* device,wchar_t (&name)[TextMax]) {
        Com<IPropertyStore> store;
        if(SUCCEEDED(device->OpenPropertyStore(STGM_READ,&store))) {
            if(bluetooth(store.p)){productName(name);return;}
            if(!wcsncmp(name,L"Speakers (",10) && inComputer(store.p) && laptop() && builtIn(device)){copy(name,L"Laptop speakers");return;}
        }
        shortName(name);
    }
    // Some sound chips carry Bluetooth themselves. The second key still names the Bluetooth device then.
    static bool bluetooth(IPropertyStore* store) {
        static const PROPERTYKEY keys[]={{{0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}},24},
            {{0xb3f8fa53,0x0004,0x438e,{0x90,0x03,0x51,0xa4,0x6e,0x13,0x9b,0xfc}},39}};
        bool is=false;
        for(const PROPERTYKEY& key:keys) {
            PROPVARIANT value={};
            if(SUCCEEDED(store->GetValue(key,&value)) && value.vt==VT_LPWSTR && value.pwszVal)
                is|=!wcsncmp(value.pwszVal,L"BTH",3) || wcsstr(value.pwszVal,L"}.BTH");
            PropVariantClear(&value);
        }
        return is;
    }
    // Windows gives everything inside the computer this one container.
    static bool inComputer(IPropertyStore* store) {
        constexpr PROPERTYKEY key={{0x8c7ed206,0x3f8a,0x4827,{0xb3,0xab,0xae,0x9e,0x1f,0xae,0xfc,0x6c}},2};
        constexpr GUID computer={0,0,0,{0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff}};
        PROPVARIANT value={};
        const bool is=SUCCEEDED(store->GetValue(key,&value)) && value.vt==VT_CLSID && value.puuid && IsEqualGUID(*value.puuid,computer);
        PropVariantClear(&value);
        return is;
    }
    static bool laptop() {return PowerDeterminePlatformRoleEx(POWER_PLATFORM_ROLE_V2)==PlatformRoleMobile;}
    // No socket involved: with one, "Speakers" could be anything plugged in. Qualcomm's driver says
    // "jack" for its built-in speakers, with a connection that is no kind of plug.
    static bool builtIn(IMMDevice* device) {
        Com<IDeviceTopology> topology;
        Com<IConnector> mine,other;
        Com<IPart> part;
        Com<IKsJackDescription> jack;
        UINT n=0;
        if(FAILED(device->Activate(__uuidof(IDeviceTopology),CLSCTX_ALL,nullptr,(void**)&topology)) || FAILED(topology->GetConnector(0,&mine)) ||
            FAILED(mine->GetConnectedTo(&other)) || FAILED(other->QueryInterface(__uuidof(IPart),(void**)&part)) ||
            FAILED(part->Activate(CLSCTX_ALL,__uuidof(IKsJackDescription),(void**)&jack)) || FAILED(jack->GetJackCount(&n)) || !n)return false;
        while(n-->0) {
            KSJACK_DESCRIPTION d={};
            if(FAILED(jack->GetJackDescription(n,&d)))return false;
            const bool plugless=d.PortConnection==ePortConnJack && (d.ConnectionType==eConnTypeAtapiInternal || d.ConnectionType==eConnTypeOtherAnalog);
            if(d.PortConnection!=ePortConnIntegratedDevice && !plugless)return false;
        }
        return true;
    }
    static void kind(const wchar_t* id,wchar_t (&name)[TextMax]) {
        wchar_t path[320];
        if(wcslen(id)<17){copy(name,L"this device");return;}
        swprintf(path,320,L"%ls%ls\\Properties",Render,id+17);
        if(!text(path,L"{a45c254e-df1c-4efd-8020-67d146a850e0},2",name))copy(name,L"this device");
    }
    // Phase's own settings on this device, the same store the engine reads.
    bool open(const wchar_t* id,DWORD access,IPropertyStore** store) {
        Com<IMMDevice> device;
        Com<IEffectStores> stores;
        DWORD state=0;
        GUID context=EffectId;
        PROPVARIANT which={};
        which.vt=VT_CLSID;which.puuid=&context;
        return on(id) && get(id,&device) && SUCCEEDED(device->GetState(&state)) && state==DEVICE_STATE_ACTIVE &&
            SUCCEEDED(device->Activate(StoresId,CLSCTX_INPROC_SERVER,&which,(void**)&stores)) &&
            SUCCEEDED(stores->OpenUserPropertyStore(access,store));
    }
};
}
