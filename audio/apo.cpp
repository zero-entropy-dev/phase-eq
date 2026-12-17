#include <stddef.h>
#include <initguid.h>
#include "apo.h"
#include <string.h>
inline void* operator new(size_t,void* ptr) noexcept{return ptr;}
using namespace phase;
static LONG objects=0;
// Opens <dll>.log or <dll>.now if whoever attached the engine created it.
// Control calls only, never from APOProcess. Without the file it stays silent.
static HANDLE beside(const wchar_t (&suffix)[5],DWORD access){
    HMODULE self=nullptr;
    wchar_t path[MAX_PATH];
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&beside),&self))return INVALID_HANDLE_VALUE;
    const DWORD n=GetModuleFileNameW(self,path,MAX_PATH-4);
    if(!n || n>=MAX_PATH-4)return INVALID_HANDLE_VALUE;
    memcpy(path+n,suffix,sizeof(suffix));
    return CreateFileW(path,access,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
}
// Speaker trial build only.
#ifdef PHASE_TRACE
#include <stdio.h>
#include <stdarg.h>
static void trace(const char* text,...){
    wchar_t host[MAX_PATH]=L"";
    HANDLE file=beside(L".log",FILE_APPEND_DATA);
    if(file==INVALID_HANDLE_VALUE)return;
    GetModuleFileNameW(nullptr,host,MAX_PATH-1);
    const wchar_t* name=wcsrchr(host,L'\\');
    SYSTEMTIME t;GetLocalTime(&t);
    char line[512];
    int used=snprintf(line,sizeof(line),"%02u:%02u:%02u.%03u %ls %lu ",t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,
        name?name+1:host,GetCurrentProcessId());
    if(used>0 && used<int(sizeof(line))-2){
        va_list args;va_start(args,text);
        const int more=vsnprintf(line+used,sizeof(line)-used-2,text,args);
        va_end(args);
        if(more>0){
            used=used+more<int(sizeof(line))-2?used+more:int(sizeof(line))-3;
            line[used++]='\r';line[used++]='\n';
            DWORD wrote;WriteFile(file,line,DWORD(used),&wrote,nullptr);
        }
    }
    CloseHandle(file);
}
#define TRACE(...) trace(__VA_ARGS__)
#else
#define TRACE(...) ((void)0)
#endif
template<class T> T* create(){
    void* memory=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(T));
    if(!memory)return nullptr;
    InterlockedIncrement(&objects);
    return new(memory) T();
}
template<class T> ULONG drop(T* p){
    LONG refs=InterlockedDecrement(&p->refs);
    if(!refs){
        p->~T();
        HeapFree(GetProcessHeap(),0,p);
        InterlockedDecrement(&objects);
    }
    return refs;
}
static HRESULT format(IAudioMediaType* type,UNCOMPRESSEDAUDIOFORMAT& f){
    if(!type)return E_POINTER;
    if(FAILED(type->GetUncompressedAudioFormat(&f)) || f.guidFormatType!=FloatId ||
       f.dwBytesPerSampleContainer!=4 || f.dwValidBitsPerSample!=32 ||
       !f.dwSamplesPerFrame || f.dwSamplesPerFrame>MaxChannels ||
       !(f.fFramesPerSecond>=44100 && f.fFramesPerSecond<=192000) ||
       f.fFramesPerSecond!=unsigned(f.fFramesPerSecond))return APOERR_FORMAT_NOT_SUPPORTED;
    return S_OK;
}
static HRESULT match(IAudioMediaType* other,IAudioMediaType* input,IAudioMediaType** supported){
    UNCOMPRESSEDAUDIOFORMAT a{},b{};
    auto hr=format(input,a);
    if(FAILED(hr))return hr;
    if(other && FAILED(format(other,b)))return APOERR_FORMAT_NOT_SUPPORTED;
    // This EQ preserves its input layout. Suggest the opposite side's format
    // when each format is valid alone but the pair would require conversion.
    const bool mismatch=other && (a.dwSamplesPerFrame!=b.dwSamplesPerFrame ||
        a.fFramesPerSecond!=b.fFramesPerSecond || a.dwChannelMask!=b.dwChannelMask);
    if(supported){
        auto result=mismatch?other:input;
        result->AddRef();*supported=result;
    }
    return mismatch?S_FALSE:S_OK;
}

// PEQ1 is the editor's little-endian profile. Never retain the property store,
// its buffers, or an endpoint reference on the audio thread.
static bool decode(const BLOB& blob,Profile& output){
    static_assert(sizeof(Band)==24 && sizeof(double)==8);
    auto bytes=blob.pBlobData;
    if(!bytes || blob.cbSize<16 || memcmp(bytes,"PEQ1",4))return false;
    Profile p{};
    memcpy(&p.count,bytes+4,4);
    if(p.count>MaxBands || blob.cbSize!=16+sizeof(Band)*p.count)return false;
    memcpy(&p.trim,bytes+8,8);
    memcpy(p.bands,bytes+16,sizeof(Band)*p.count);
    Plan plan;
    if(!prepare(plan,p,48000))return false;
    output=p;
    return true;
}
static bool enabled(const Profile& p){
    if(p.trim!=0)return true;
    for(unsigned i=0;i<p.count;i++)if(p.bands[i].db!=0)return true;
    return false;
}

// Control calls may overlap. No lock, device, COM or property access in APOProcess.
struct Guard {
    SRWLOCK* lock;
    explicit Guard(SRWLOCK& l):lock(&l){AcquireSRWLockExclusive(lock);}
    ~Guard(){ReleaseSRWLockExclusive(lock);}
};
// What this process is running right now, so the editor need not guess.
// Read by WindowsOutput.Poll in ../WindowsEq.cs. Keep both layouts in step.
struct Running {
    DWORD state;      // 0 free, 1 processing, 2 off in Windows, 3 raw stream
    DWORD blocks;     // Processed by the last control call. Not live.
    ULONGLONG curve;  // FNV-1a of the PEQ1 bytes
    ULONGLONG output; // FNV-1a of the endpoint ID in UTF-16
};
static struct {char magic[4];DWORD pid,changes,count;Running streams[32];} now={{'P','N','O','W'},0,0,32,{}};
static SRWLOCK nowLock=SRWLOCK_INIT;
static void add(ULONGLONG& hash,const void* data,size_t size){
    auto bytes=static_cast<const BYTE*>(data);
    for(size_t i=0;i<size;i++)hash=(hash^bytes[i])*0x100000001b3;
}
static ULONGLONG fingerprint(const Profile& p){
    ULONGLONG hash=0xcbf29ce484222325;
    add(hash,"PEQ1",4);add(hash,&p.count,4);add(hash,&p.trim,8);add(hash,p.bands,sizeof(Band)*p.count);
    return hash;
}
static ULONGLONG fingerprint(IMMDevice* device){
    LPWSTR id=nullptr;
    if(!device || FAILED(device->GetId(&id)) || !id)return 0;
    ULONGLONG hash=0xcbf29ce484222325;
    add(hash,id,wcslen(id)*sizeof(wchar_t));
    CoTaskMemFree(id);
    return hash;
}
static void report(int& index,DWORD state,LONG blocks,const Profile& p,ULONGLONG output){
    Guard guard(nowLock);
    for(int i=0;index<0 && state && i<32;i++)if(!now.streams[i].state)index=i;
    if(index<0)return;
    now.streams[index]=state?Running{state,DWORD(blocks),fingerprint(p),output}:Running{};
    if(!state)index=-1;
    now.pid=GetCurrentProcessId();
    now.changes++;
    HANDLE file=beside(L".now",FILE_WRITE_DATA);
    if(file==INVALID_HANDLE_VALUE)return;
    DWORD wrote;
    WriteFile(file,&now,sizeof(now),&wrote,nullptr);
    CloseHandle(file);
}
static bool sameOutput(IMMDevice* a,IMMDevice* b){
    if(!a || !b)return false;
    if(a==b)return true;
    LPWSTR left=nullptr,right=nullptr;
    bool same=SUCCEEDED(a->GetId(&left)) && SUCCEEDED(b->GetId(&right)) &&
        left && right && !wcscmp(left,right);
    CoTaskMemFree(left);CoTaskMemFree(right);return same;
}
static bool readProfile(IPropertyStore* store,Profile& p){
    PROPVARIANT value{};
    bool valid=store && SUCCEEDED(store->GetValue(ProfileKey,&value)) &&
        value.vt==VT_BLOB && decode(value.blob,p);
    PropVariantClear(&value);return valid;
}
// An absent key uses the Windows default. Do not enable processing on
// unreadable or malformed values. The next valid notification can recover.
static bool effectsBlocked(IPropertyStore* store){
    PROPVARIANT value{};
    const auto hr=store?store->GetValue(PKEY_AudioEndpoint_Disable_SysFx,&value):E_POINTER;
    const bool blocked=FAILED(hr) || (value.vt!=VT_EMPTY &&
        (value.vt!=VT_UI4 || value.ulVal!=ENDPOINT_SYSFX_ENABLED));
    PropVariantClear(&value);
    return blocked;
}
struct Effect final:IAudioProcessingObject,IAudioProcessingObjectConfiguration,IAudioProcessingObjectRT,IAudioSystemEffects3,IAudioProcessingObjectNotifications,ICurve{
    LONG refs=1;
    bool ready=false,locked=false,discovery=false,bypass=false,masterOff=false;
    SRWLOCK control=SRWLOCK_INIT;
    IMMDevice* endpoint=nullptr;
    HANDLE changes=nullptr,changes3=nullptr;
    ~Effect(){
        report(stream,0,0,profile,0);
        if(endpoint)endpoint->Release();
        if(changes)CloseHandle(changes);
        if(changes3)CloseHandle(changes3);
    }
    unsigned rate=0,maxFrames=0;
    Engine engine{};
    Profile profile{};
    // Three slots: writer, exchange, reader. Publishing replaces an unconsumed
    // edit. A plan being copied by the audio thread is never overwritten.
    Plan slots[3]{};
    static constexpr LONG Dirty=4;
    static constexpr LONG ResetHistory=1,PassThrough=2;
    LONG writer=0,middle=1,reader=2,renderFlags=0;
    bool deferred=false; // Audio thread only; reader owns the pending plan.
    LONG blocks=0;
    int stream=-1; // Place in the shared report while locked.
    ULONGLONG output=0;
    void reportRunning(){report(stream,bypass?3:masterOff?2:1,blocks,profile,output);}
#ifdef PHASE_TRACE
    LONG audible=0,applied=0; // Logged at unlock.
#endif
    // Microsoft requires APOs to support COM aggregation. The inner identity
    // owns the lifetime. Every other interface defers to the outer object.
    struct Inner final:IUnknown {
        Effect* owner=nullptr;
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** result) override{
            if(!result)return E_POINTER;
            if(id!=IID_IUnknown)return owner->find(id,result);
            *result=this;AddRef();return S_OK;
        }
        ULONG STDMETHODCALLTYPE AddRef() override{return InterlockedIncrement(&owner->refs);}
        ULONG STDMETHODCALLTYPE Release() override{return drop(owner);}
    } inner;
    IUnknown* outer=nullptr; // Not counted. The outer object outlives this one.
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** result) override{
        return outer?outer->QueryInterface(id,result):find(id,result);
    }
    HRESULT find(REFIID id,void** result){
        if(!result)return E_POINTER;
        *result=nullptr;
        if(id==IID_IUnknown || id==BaseId)*result=static_cast<IAudioProcessingObject*>(this);
        else if(id==ConfigId)*result=static_cast<IAudioProcessingObjectConfiguration*>(this);
        else if(id==RtId)*result=static_cast<IAudioProcessingObjectRT*>(this);
        else if(id==EffectsId || id==Effects2Id || id==Effects3Id)*result=static_cast<IAudioSystemEffects3*>(this);
        else if(id==NotificationsId)*result=static_cast<IAudioProcessingObjectNotifications*>(this);
        else if(id==CurveId)*result=static_cast<ICurve*>(this);
        else return E_NOINTERFACE;
        AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return outer?outer->AddRef():InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override{return outer?outer->Release():drop(this);}
    HRESULT STDMETHODCALLTYPE Initialize(UINT32 n,BYTE* data) override{
        if(ready)return APOERR_ALREADY_INITIALIZED;
        if(!n && !data){ready=true;return S_OK;}
        if(data && n==sizeof(APOInitSystemEffects3)){
            static_assert(sizeof(APOInitSystemEffects3)!=sizeof(APOInitSystemEffects2));
            APOInitSystemEffects3 init{};memcpy(&init,data,n);
            if(init.APOInit.cbSize!=n)return E_INVALIDARG;
            if(init.APOInit.clsid!=ClassId)return APOERR_INVALID_APO_CLSID;
            discovery=init.InitializeForDiscoveryOnly!=FALSE;
            bypass=init.AudioProcessingMode==RawMode;
            masterOff=init.pAPOEndpointProperties && effectsBlocked(init.pAPOEndpointProperties);
            auto devices=init.pDeviceCollection;
            UINT count=0;
            if(!bypass && devices && SUCCEEDED(devices->GetCount(&count)) && count &&
               SUCCEEDED(devices->Item(count-1,&endpoint)) && endpoint){
                IPropertyStore* store=nullptr;
                output=fingerprint(endpoint);
                if(SUCCEEDED(userStore(endpoint,STGM_READ,&store))){
                    const bool read=readProfile(store,profile);store->Release();
                    (void)read;
                    TRACE("settings store readable, profile %s",read?"read":"absent, starting flat");
                }else TRACE("settings store unavailable, starting flat");
            }
            TRACE("initialize v3 discovery=%d raw=%d masterOff=%d endpoint=%d bands=%u",
                discovery,bypass,masterOff,endpoint!=nullptr,profile.count);
            ready=true;return S_OK;
        }
        if(!data || (n!=sizeof(APOInitSystemEffects) && n!=sizeof(APOInitSystemEffects2)))return E_INVALIDARG;
        APOInitSystemEffects2 init{};
        static_assert(sizeof(APOInitSystemEffects)==offsetof(APOInitSystemEffects2,nSoftwareIoDeviceInCollection));
        memcpy(&init,data,n);
        if(init.APOInit.cbSize!=n)return E_INVALIDARG;
        if(init.APOInit.clsid!=ClassId)return APOERR_INVALID_APO_CLSID;
        discovery=init.InitializeForDiscoveryOnly!=FALSE;
        bypass=init.AudioProcessingMode==RawMode;
        auto store=init.pAPOSystemEffectsProperties;
        if(store && !bypass){
            PROPVARIANT value{};
            if(SUCCEEDED(store->GetValue(PKEY_AudioEndpoint_Disable_SysFx,&value)))
                bypass=value.vt==VT_UI4 && value.ulVal==ENDPOINT_SYSFX_DISABLED;
            PropVariantClear(&value);
            if(!bypass)readProfile(store,profile);
        }
        TRACE("initialize legacy bytes=%u discovery=%d bypass=%d bands=%u",n,discovery,bypass,profile.count);
        ready=true;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetApoNotificationRegistrationInfo(APO_NOTIFICATION_DESCRIPTOR** out,DWORD* count) override{
        if(!out || !count)return E_POINTER;
        *out=nullptr;*count=0;
        if(!ready)return APOERR_NOT_INITIALIZED;
        if(!endpoint || bypass)return S_OK;
        auto d=static_cast<APO_NOTIFICATION_DESCRIPTOR*>(CoTaskMemAlloc(2*sizeof(APO_NOTIFICATION_DESCRIPTOR)));
        if(!d)return E_OUTOFMEMORY;
        *d={};d->type=APO_NOTIFICATION_TYPE_SYSTEM_EFFECTS_PROPERTY_CHANGE;
        endpoint->AddRef();
        d->audioSystemEffectsPropertyChange={endpoint,ClassId};
        d[1]={};d[1].type=APO_NOTIFICATION_TYPE_ENDPOINT_PROPERTY_CHANGE;
        endpoint->AddRef();
        d[1].audioEndpointPropertyChange.device=endpoint;
        TRACE("notifications requested");
        *out=d;*count=2;return S_OK;
    }
    void signalChange(){
        if(changes)SetEvent(changes);
        if(changes3)SetEvent(changes3);
    }
    void STDMETHODCALLTYPE HandleNotification(APO_NOTIFICATION* notice) override{
        if(!notice || !endpoint || bypass)return;
        if(notice->type==APO_NOTIFICATION_TYPE_ENDPOINT_PROPERTY_CHANGE){
            const auto& c=notice->audioEndpointPropertyChange;
            if(c.propertyKey.fmtid!=PKEY_AudioEndpoint_Disable_SysFx.fmtid ||
               c.propertyKey.pid!=PKEY_AudioEndpoint_Disable_SysFx.pid || !sameOutput(endpoint,c.endpoint))return;
            Guard guard(control);
            bool blocked=effectsBlocked(c.propertyStore);
            if(blocked==masterOff)return;
            TRACE("Windows enhancements switch %s",blocked?"off":"on");
            masterOff=blocked;
            InterlockedExchange(&renderFlags,blocked?PassThrough:ResetHistory);
            if(locked)reportRunning();
            if(enabled(profile))signalChange();
            return;
        }
        if(notice->type!=APO_NOTIFICATION_TYPE_SYSTEM_EFFECTS_PROPERTY_CHANGE)return;
        const auto& c=notice->audioSystemEffectsPropertyChange;
        if(c.propertyStoreContext!=ClassId || c.propertyStoreType!=AUDIO_SYSTEMEFFECTS_PROPERTYSTORE_TYPE_USER ||
           c.propertyKey.fmtid!=ProfileKey.fmtid || c.propertyKey.pid!=ProfileKey.pid || !sameOutput(endpoint,c.endpoint))return;
        Guard guard(control);
        Profile latest{};
        // Keep the last valid curve on a bad update. Bypass is an explicit flat profile.
        if(readProfile(c.propertyStore,latest)){
            const auto hr=publish(&latest);
            (void)hr;
            TRACE("curve notification bands=%u hr=0x%08lX locked=%d",latest.count,DWORD(hr),locked);
        }else TRACE("curve notification unreadable, keeping last curve");
    }
    HRESULT STDMETHODCALLTYPE SetAudioSystemEffectState(GUID,AUDIO_SYSTEMEFFECT_STATE) override{
        return E_NOTIMPL; // The editor controls bypass. Never advertise a second state writer.
    }
    HRESULT STDMETHODCALLTYPE GetControllableSystemEffectsList(AUDIO_SYSTEMEFFECT** ids,UINT* count,HANDLE notify) override{
        return list(ids,count,notify,changes3);
    }
    HRESULT STDMETHODCALLTYPE GetEffectsList(GUID** ids,UINT* count,HANDLE notify) override{
        return list(ids,count,notify,changes);
    }
    template<typename T> HRESULT list(T** ids,UINT* count,HANDLE notify,HANDLE& subscription){
        Guard guard(control);
        if(!ids || !count)return E_POINTER;
        *ids=nullptr;*count=0;
        if(!ready)return APOERR_NOT_INITIALIZED;
        HANDLE copy=nullptr;
        if(notify && !DuplicateHandle(GetCurrentProcess(),notify,GetCurrentProcess(),&copy,
                EVENT_MODIFY_STATE,FALSE,0))return HRESULT_FROM_WIN32(GetLastError());
        const bool on=!masterOff && enabled(profile);
        if(on || (!__is_same(T,GUID) && !bypass)){
            *ids=static_cast<T*>(CoTaskMemAlloc(sizeof(T)));
            if(!*ids){if(copy)CloseHandle(copy);return E_OUTOFMEMORY;}
            if constexpr(__is_same(T,GUID))**ids=EqualizerId;
            else **ids={EqualizerId,FALSE,on?AUDIO_SYSTEMEFFECT_STATE_ON:AUDIO_SYSTEMEFFECT_STATE_OFF};
            *count=1;
        }
        if(subscription)CloseHandle(subscription);
        subscription=copy;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetRegistrationProperties(APO_REG_PROPERTIES** out) override{
        if(!out)return E_POINTER;
        auto p=static_cast<APO_REG_PROPERTIES*>(CoTaskMemAlloc(sizeof(APO_REG_PROPERTIES)));
        *out=p;if(!p)return E_OUTOFMEMORY;
        *p={ClassId,APO_FLAG(APO_FLAG_DEFAULT|APO_FLAG_INPLACE),L"Phase Parametric EQ",L"Phase",
            0,1,1,1,1,1,0xffffffff,1,{BaseId}};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetLatency(HNSTIME* t) override{
        if(!t)return E_POINTER;*t=0;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetInputChannelCount(UINT32* n) override{
        if(!n)return E_POINTER;*n=engine.channels;return locked?S_OK:APOERR_NOT_INITIALIZED;
    }
    HRESULT STDMETHODCALLTYPE Reset() override{
        if(!ready)return APOERR_NOT_INITIALIZED;
        InterlockedOr(&renderFlags,ResetHistory);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE IsInputFormatSupported(IAudioMediaType* a,IAudioMediaType* b,IAudioMediaType** out) override{return match(a,b,out);}
    HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(IAudioMediaType* a,IAudioMediaType* b,IAudioMediaType** out) override{return match(a,b,out);}
    HRESULT STDMETHODCALLTYPE LockForProcess(UINT32 n,APO_CONNECTION_DESCRIPTOR** in,UINT32 m,APO_CONNECTION_DESCRIPTOR** out) override{
        Guard guard(control);
        if(!ready)return APOERR_NOT_INITIALIZED;
        if(locked)return APOERR_APO_LOCKED;
        if(discovery)return E_UNEXPECTED;
        if(n!=1 || m!=1)return APOERR_NUM_CONNECTIONS_INVALID;
        if(!in || !out || !*in || !*out)return E_POINTER;
        UNCOMPRESSEDAUDIOFORMAT f{};
        if(FAILED(format((*in)->pFormat,f)) || !(*out)->pFormat ||
           match((*out)->pFormat,(*in)->pFormat,nullptr)!=S_OK)return APOERR_INVALID_CONNECTION_FORMAT;
        maxFrames=(*in)->u32MaxFrameCount;
        if(!maxFrames || (*out)->u32MaxFrameCount<maxFrames)return APOERR_INVALID_OUTPUT_MAXFRAMECOUNT;
        rate=unsigned(f.fFramesPerSecond);
        if(!engine.init(rate,f.dwSamplesPerFrame,profile))return E_INVALIDARG;
        renderFlags=masterOff?PassThrough:0;
        writer=0;middle=1;reader=2;deferred=false;locked=true;
        blocks=0;
#ifdef PHASE_TRACE
        audible=applied=0;
#endif
        reportRunning();
        TRACE("locked %u Hz, %u channels, up to %u frames",rate,f.dwSamplesPerFrame,maxFrames);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UnlockForProcess() override{
        Guard guard(control);
        if(!locked)return APOERR_ALREADY_UNLOCKED;
        TRACE("unlocked after blocks=%ld with sound=%ld live curve changes=%ld",blocks,audible,applied);
        locked=false;
        report(stream,0,0,profile,0);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetCurve(const Profile* p) override{
        Guard guard(control);
        return publish(p);
    }
    HRESULT publish(const Profile* p){
        if(!p)return E_POINTER;
        if(!ready)return APOERR_NOT_INITIALIZED;
        if(bypass)return E_ACCESSDENIED;
        Plan plan;
        if(!prepare(plan,*p,locked?rate:48000))return E_INVALIDARG;
        bool same=profile.count==p->count && profile.trim==p->trim;
        for(unsigned i=0;same && i<p->count;++i){
            const auto& a=profile.bands[i];const auto& b=p->bands[i];
            same=a.hz==b.hz && a.db==b.db && a.q==b.q;
        }
        if(same)return S_OK;
        if(locked){
            slots[writer]=plan;
            writer=InterlockedExchange(&middle,writer|Dirty)&~Dirty;
        }
        const bool changed=enabled(profile)!=enabled(*p);
        profile=*p;
        if(locked)reportRunning();
        if(changed && !masterOff)signalChange();
        return S_OK;
    }
    UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32 n) override{return n;}
    UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32 n) override{return n;}
    void STDMETHODCALLTYPE APOProcess(UINT32 n,APO_CONNECTION_PROPERTY** inputs,UINT32 m,APO_CONNECTION_PROPERTY** outputs) override{
        if(m!=1 || !outputs || !*outputs)return;
        auto& out=**outputs;
        if(!locked || n!=1 || !inputs || !*inputs || !out.pBuffer){
            out.u32BufferFlags=BUFFER_INVALID;out.u32ValidFrameCount=0;return;
        }
        const auto in=**inputs;
        if(in.u32ValidFrameCount>maxFrames || (in.u32BufferFlags!=BUFFER_SILENT &&
           (in.u32BufferFlags!=BUFFER_VALID || !in.pBuffer))){
            out.u32BufferFlags=BUFFER_INVALID;out.u32ValidFrameCount=0;return;
        }
        ++blocks;
#ifdef PHASE_TRACE
        if(in.u32BufferFlags==BUFFER_VALID)++audible;
#endif
        // Master off takes priority over an in-flight curve fade. Preserve
        // the newest queued plan for a clean restart when enabled again.
        const LONG flags=InterlockedAnd(&renderFlags,PassThrough);
        if(flags&PassThrough){
            const size_t bytes=size_t(in.u32ValidFrameCount)*engine.channels*sizeof(float);
            if(in.u32BufferFlags==BUFFER_SILENT)memset((void*)out.pBuffer,0,bytes);
            else if(in.pBuffer!=out.pBuffer)memcpy((void*)out.pBuffer,(void*)in.pBuffer,bytes);
            out.u32ValidFrameCount=in.u32ValidFrameCount;
            out.u32BufferFlags=in.u32BufferFlags;
            return;
        }
        const bool reset=(flags&ResetHistory)!=0;
        if(reset)engine.reset();
        // Inspect new requests even mid-fade. A reversal can use both live
        // banks immediately; a third curve stays in the reader slot until free.
        const bool fresh=(InterlockedCompareExchange(&middle,0,0)&Dirty)!=0;
        if(fresh)reader=InterlockedExchange(&middle,reader)&~Dirty;
        if(fresh || (deferred && !engine.left)){
            deferred=!engine.update(slots[reader]);
#ifdef PHASE_TRACE
            if(!deferred)++applied;
#endif
            if(reset)engine.reset();
        }
        auto dst=reinterpret_cast<float*>(out.pBuffer);
        engine.process(in.u32BufferFlags==BUFFER_SILENT?nullptr:reinterpret_cast<float*>(in.pBuffer),dst,in.u32ValidFrameCount);
        out.u32ValidFrameCount=in.u32ValidFrameCount;
        out.u32BufferFlags=BUFFER_VALID;
        if(in.u32BufferFlags==BUFFER_SILENT){
            out.u32BufferFlags=BUFFER_SILENT;
            for(size_t i=0;i<size_t(engine.channels)*in.u32ValidFrameCount;i++)
                if(dst[i]!=0){out.u32BufferFlags=BUFFER_VALID;break;}
        }
    }
};

struct Factory final:IClassFactory {
    LONG refs=1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override{
        if(!out)return E_POINTER;*out=nullptr;
        if(id!=IID_IUnknown && id!=IID_IClassFactory)return E_NOINTERFACE;
        *out=static_cast<IClassFactory*>(this);AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override{return drop(this);}
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override{
        if(lock)InterlockedIncrement(&objects);else InterlockedDecrement(&objects);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer,REFIID id,void** out) override{
        if(!out)return E_POINTER;*out=nullptr;
        TRACE("create aggregated=%d",outer!=nullptr);
        // COM gives an aggregating caller only the inner identity.
        if(outer && id!=IID_IUnknown)return E_NOINTERFACE;
        auto p=create<Effect>();if(!p)return E_OUTOFMEMORY;
        p->inner.owner=p;p->outer=outer;
        if(outer){*out=&p->inner;return S_OK;}
        auto hr=p->QueryInterface(id,out);p->Release();return hr;
    }
};
extern "C" HRESULT __stdcall DllGetClassObject(REFCLSID cls,REFIID id,void** out){
    if(!out)return E_POINTER;*out=nullptr;
    TRACE("class requested known=%d",cls==ClassId);
    if(cls!=ClassId)return CLASS_E_CLASSNOTAVAILABLE;
    auto p=create<Factory>();if(!p)return E_OUTOFMEMORY;
    auto hr=p->QueryInterface(id,out);p->Release();return hr;
}
extern "C" HRESULT __stdcall DllCanUnloadNow(){
    return InterlockedCompareExchange(&objects,0,0)?S_FALSE:S_OK;
}
