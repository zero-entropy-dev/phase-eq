// Compiled into PhaseLab.dll only. Each output has its own Windows memory
// store. Only the endpoint and Windows' notification delivery are simulated.
#include <initguid.h>
#include "apo.h"
#include "testformat.h"
using namespace phase;
#define API extern "C" __declspec(dllexport)
#define TRY(call) do{HRESULT result=(call);if(FAILED(result))return result;}while(0)

constexpr GUID DeviceId={0xd666063f,0x1587,0x4e43,{0x81,0xf1,0xb9,0x48,0xe8,0x07,0x36,0x3f}};
constexpr GUID ManagerId={0x77aa99a0,0x1bd6,0x484f,{0x8b,0xc7,0x2c,0x65,0x4c,0x9a,0x9b,0x6f}};
constexpr GUID SessionsId={0xe2f5bb11,0x0570,0x40ca,{0xac,0xdd,0x3a,0xa0,0x12,0x77,0xde,0xe8}};
constexpr GUID SessionId={0xf4b1a599,0x7266,0x4319,{0xa8,0xca,0xe7,0x0a,0xcb,0x11,0xe8,0xcd}};
// The leading methods of audiopolicy.h's session interfaces that the app calls.
struct Session:IUnknown{virtual HRESULT STDMETHODCALLTYPE GetState(int* out)=0;};
struct Sessions:IUnknown{
    virtual HRESULT STDMETHODCALLTYPE GetCount(int* out)=0;
    virtual HRESULT STDMETHODCALLTYPE GetSession(int index,Session** out)=0;
};
struct Manager:IUnknown{
    virtual HRESULT STDMETHODCALLTYPE GetAudioSessionControl()=0;
    virtual HRESULT STDMETHODCALLTYPE GetSimpleAudioVolume()=0;
    virtual HRESULT STDMETHODCALLTYPE GetSessionEnumerator(Sessions** out)=0;
};
struct Output final:IMMDevice,IMMDeviceCollection,IAudioSystemEffectsPropertyStore,Manager,Sessions,Session {
    LONG refs=1;
    bool sounding=false;
    bool connected=false;
    bool discardNextCommit=false;
    IPropertyStore* store=nullptr;
    IPropertyStore* properties=nullptr;
    IAudioProcessingObject* effect=nullptr;
    IAudioProcessingObjectRT* rt=nullptr;
    IAudioProcessingObjectConfiguration* config=nullptr;
    IAudioProcessingObjectNotifications* listener=nullptr;
    IAudioSystemEffects3* states=nullptr;
    Format media;
    bool locked=false;
    HANDLE event=nullptr;

    ULONG STDMETHODCALLTYPE AddRef() override{return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override{return InterlockedDecrement(&refs);}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override{
        *out=nullptr;
        if(id==IID_IUnknown || id==DeviceId)*out=static_cast<IMMDevice*>(this);
        else if(id==FxStoreId)*out=static_cast<IAudioSystemEffectsPropertyStore*>(this);
        else if(id==ManagerId)*out=static_cast<Manager*>(this);
        else if(id==SessionsId)*out=static_cast<Sessions*>(this);
        else if(id==SessionId)*out=static_cast<Session*>(this);
        else return E_NOINTERFACE;
        AddRef();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetAudioSessionControl() override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE GetSimpleAudioVolume() override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE GetSessionEnumerator(Sessions** out) override{*out=this;AddRef();return S_OK;}
    // One idle app is always listed, as on a real PC.
    HRESULT STDMETHODCALLTYPE GetCount(int* out) override{*out=1;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetSession(int,Session** out) override{*out=this;AddRef();return S_OK;}
    HRESULT STDMETHODCALLTYPE GetState(int* out) override{*out=sounding?1:0;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetCount(UINT* n) override{*n=2;return S_OK;}
    HRESULT STDMETHODCALLTYPE Item(UINT i,IMMDevice** out) override{
        if(i!=1)return E_INVALIDARG;
        *out=this;AddRef();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Activate(REFIID id,DWORD,PROPVARIANT* v,void** out) override{
        if(!connected)return HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED);
        if(id==ManagerId){*out=static_cast<Manager*>(this);AddRef();return S_OK;}
        if(id!=FxStoreId || !v || v->vt!=VT_CLSID || *v->puuid!=ClassId)return E_INVALIDARG;
        *out=static_cast<IAudioSystemEffectsPropertyStore*>(this);AddRef();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OpenUserPropertyStore(DWORD mode,IPropertyStore** out) override{
        if(mode!=STGM_READ && mode!=STGM_READWRITE)return E_ACCESSDENIED;
        // Commit succeeds on a private copy, but a new reader sees the old curve.
        if(mode==STGM_READWRITE && discardNextCommit){
            discardNextCommit=false;
            return PSCreateMemoryPropertyStore(IID_IPropertyStore,(void**)out);
        }
        *out=store;store->AddRef();return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetId(LPWSTR* out) override;
    HRESULT STDMETHODCALLTYPE GetState(DWORD*) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE OpenPropertyStore(DWORD,IPropertyStore**) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE OpenDefaultPropertyStore(DWORD,IPropertyStore**) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE OpenVolatilePropertyStore(DWORD,IPropertyStore**) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE ResetUserPropertyStore() override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE ResetVolatilePropertyStore() override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE RegisterPropertyChangeNotification(IAudioSystemEffectsPropertyChangeNotificationClient*) override{return E_NOTIMPL;}
    HRESULT STDMETHODCALLTYPE UnregisterPropertyChangeNotification(IAudioSystemEffectsPropertyChangeNotificationClient*) override{return E_NOTIMPL;}

    HRESULT connect(IClassFactory* factory){
        if(!store)TRY(PSCreateMemoryPropertyStore(IID_IPropertyStore,(void**)&store));
        if(!properties)TRY(PSCreateMemoryPropertyStore(IID_IPropertyStore,(void**)&properties));
        connected=true;
        TRY(factory->CreateInstance(nullptr,BaseId,(void**)&effect));
        APOInitSystemEffects3 init{};
        init.APOInit={sizeof(init),ClassId};
        init.pDeviceCollection=this;
        init.pAPOEndpointProperties=properties;
        TRY(effect->Initialize(sizeof(init),(BYTE*)&init));
        TRY(effect->QueryInterface(NotificationsId,(void**)&listener));
        TRY(effect->QueryInterface(Effects3Id,(void**)&states));
        TRY(effect->QueryInterface(RtId,(void**)&rt));
        TRY(effect->QueryInterface(ConfigId,(void**)&config));
        APO_NOTIFICATION_DESCRIPTOR* subs=nullptr;DWORD n=0;
        TRY(listener->GetApoNotificationRegistrationInfo(&subs,&n));
        if(n!=2 || !subs || subs->type!=APO_NOTIFICATION_TYPE_SYSTEM_EFFECTS_PROPERTY_CHANGE ||
           subs[1].type!=APO_NOTIFICATION_TYPE_ENDPOINT_PROPERTY_CHANGE)return E_FAIL;
        auto sub=subs->audioSystemEffectsPropertyChange;
        auto device=subs[1].audioEndpointPropertyChange.device;
        CoTaskMemFree(subs);
        if(sub.device!=this || sub.propertyStoreContext!=ClassId || device!=this)return E_FAIL;
        device->Release();
        sub.device->Release();
        event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!event)return E_FAIL;
        BOOL on;
        TRY(status(&on));
        APO_CONNECTION_DESCRIPTOR d{};
        d.u32Signature=APO_CONNECTION_DESCRIPTOR_SIGNATURE;
        d.pFormat=&media;d.u32MaxFrameCount=480;
        auto desc=&d;
        TRY(config->LockForProcess(1,&desc,1,&desc));
        locked=true;return S_OK;
    }
    HRESULT status(BOOL* on){
        AUDIO_SYSTEMEFFECT* list=nullptr;UINT count=0;
        TRY(states->GetControllableSystemEffectsList(&list,&count,event));
        bool valid=count==1 && list && list->id==EqualizerId && !list->canSetState;
        *on=valid && list->state==AUDIO_SYSTEMEFFECT_STATE_ON;
        CoTaskMemFree(list);
        return valid?S_OK:E_FAIL;
    }
    void disconnect(){
        connected=false;
        if(locked){config->UnlockForProcess();locked=false;}
        if(config){config->Release();config=nullptr;}
        if(rt){rt->Release();rt=nullptr;}
        if(listener){listener->Release();listener=nullptr;}
        if(states){states->Release();states=nullptr;}
        if(effect){effect->Release();effect=nullptr;}
        if(event){CloseHandle(event);event=nullptr;}
    }
};
static Output outputs[2];
HRESULT Output::GetId(LPWSTR* out){
    *out=(LPWSTR)CoTaskMemAlloc(2*sizeof(WCHAR));
    if(!*out)return E_OUTOFMEMORY;
    (*out)[0]=this==outputs?L'A':L'B';(*out)[1]=0;return S_OK;
}
static HMODULE module;
static IClassFactory* factory;
API HRESULT LabOpen(const wchar_t* path){
    module=LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
    if(!module)return HRESULT_FROM_WIN32(GetLastError());
    auto open=(decltype(&DllGetClassObject))GetProcAddress(module,"DllGetClassObject");
    if(!open)return E_FAIL;
    TRY(open(ClassId,IID_IClassFactory,(void**)&factory));
    for(auto& o:outputs)TRY(o.connect(factory));
    return S_OK;
}
API HRESULT LabConnect(unsigned index,BOOL on){
    if(index>=2)return E_INVALIDARG;
    auto& o=outputs[index];o.disconnect();
    if(o.refs!=1)return E_FAIL;
    return on?o.connect(factory):S_OK;
}
API HRESULT LabClose(){
    bool clean=true;
    for(auto& o:outputs){
        o.disconnect();
        if(o.store){o.store->Release();o.store=nullptr;}
        if(o.properties){o.properties->Release();o.properties=nullptr;}
        clean=clean && o.refs==1;
    }
    if(factory){factory->Release();factory=nullptr;}
    if(module){
        auto unload=(decltype(&DllCanUnloadNow))GetProcAddress(module,"DllCanUnloadNow");
        if(!unload || unload()!=S_OK)return E_FAIL;
        FreeLibrary(module);module=nullptr;
    }
    return clean?S_OK:E_FAIL;
}
API HRESULT LabDiscardNextCommit(unsigned index){
    if(index>=2 || !outputs[index].connected)return E_INVALIDARG;
    outputs[index].discardNextCommit=true;
    return S_OK;
}
API HRESULT LabMaster(unsigned index,BOOL on){
    if(index>=2 || !outputs[index].connected)return E_INVALIDARG;
    auto& o=outputs[index];
    PROPVARIANT value{};
    value.vt=VT_UI4;
    value.ulVal=on?ENDPOINT_SYSFX_ENABLED:ENDPOINT_SYSFX_DISABLED;
    TRY(o.properties->SetValue(PKEY_AudioEndpoint_Disable_SysFx,value));
    TRY(o.properties->Commit());
    APO_NOTIFICATION msg{};
    msg.type=APO_NOTIFICATION_TYPE_ENDPOINT_PROPERTY_CHANGE;
    msg.audioEndpointPropertyChange={&o,o.properties,PKEY_AudioEndpoint_Disable_SysFx};
    for(auto& target:outputs)if(target.listener)target.listener->HandleNotification(&msg);
    return S_OK;
}
API HRESULT LabVerify(unsigned index,const BYTE* data,ULONG bytes){
    if(index>=2 || !data || bytes<16 || bytes>MaxProfileBytes)return E_INVALIDARG;
    return verifyProfile(&outputs[index],data,bytes);
}
API HRESULT LabVerifyStart(unsigned index,const BYTE* data,ULONG bytes){
    if(index>=2 || !data || bytes<16 || bytes>MaxProfileBytes)return E_INVALIDARG;
    return verifyStart(&outputs[index],data,bytes);
}
// Lets the app's own Windows code run against these stores.
API HRESULT LabDevice(unsigned index,IMMDevice** out){
    if(index>=2 || !out)return E_INVALIDARG;
    *out=&outputs[index];outputs[index].AddRef();return S_OK;
}
API HRESULT LabSounding(unsigned index,BOOL on){
    if(index>=2)return E_INVALIDARG;
    outputs[index].sounding=on;return S_OK;
}
// Stands in for Windows delivering a change some time after the write.
API HRESULT LabNotify(unsigned index){
    if(index>=2 || !outputs[index].store)return E_INVALIDARG;
    auto& o=outputs[index];
    APO_NOTIFICATION msg{};
    msg.type=APO_NOTIFICATION_TYPE_SYSTEM_EFFECTS_PROPERTY_CHANGE;
    msg.audioSystemEffectsPropertyChange={&o,ClassId,AUDIO_SYSTEMEFFECTS_PROPERTYSTORE_TYPE_USER,o.store,ProfileKey};
    // Deliberately deliver to both so an endpoint isolation bug changes the test signal.
    for(auto& target:outputs)if(target.listener)target.listener->HandleNotification(&msg);
    return S_OK;
}
API HRESULT LabWrite(unsigned index,BYTE* data,ULONG bytes){
    if(index>=2 || !data || bytes>MaxProfileBytes)return E_INVALIDARG;
    TRY(writeProfile(&outputs[index],data,bytes));
    return LabNotify(index);
}
// Called solely by the lab audio worker, while WPF publishes edits.
API HRESULT LabRender(unsigned index){
    if(index>=2 || !outputs[index].locked)return E_INVALIDARG;
    float data[256]={.25f};
    APO_CONNECTION_PROPERTY in{UINT_PTR(data),128,BUFFER_VALID,APO_CONNECTION_PROPERTY_SIGNATURE};
    auto out=in;auto a=&in,b=&out;
    outputs[index].rt->APOProcess(1,&a,1,&b);
    if(out.u32BufferFlags!=BUFFER_VALID || out.u32ValidFrameCount!=128)return E_FAIL;
    for(int i=0;i<256;i+=2)
        if(!isfinite(data[i]) || fabs(data[i])>.5 || data[i+1]!=0)return E_FAIL;
    return S_OK;
}
// The offline driver-trial fixture uses the same APO entry point as the editor lab.
API HRESULT LabBlock(unsigned index,float* data){
    if(index>=2 || !outputs[index].locked)return E_INVALIDARG;
    APO_CONNECTION_PROPERTY in{UINT_PTR(data),480,BUFFER_VALID,APO_CONNECTION_PROPERTY_SIGNATURE};
    auto out=in;auto a=&in,b=&out;
    outputs[index].rt->APOProcess(1,&a,1,&b);
    return out.u32BufferFlags==BUFFER_VALID && out.u32ValidFrameCount==480?S_OK:E_FAIL;
}
API HRESULT LabMeasure(unsigned index,double* db,BOOL* on,BOOL* signalled){
    if(index>=2 || !outputs[index].locked)return E_INVALIDARG;
    auto& o=outputs[index];
    *signalled=WaitForSingleObject(o.event,0)==WAIT_OBJECT_0;
    TRY(o.status(on));
    float data[960];
    double energy=0;
    for(int block=0;block<20;block++){
        for(int i=0;i<480;++i){data[2*i]=float(.25*sin(6.283185307179586*i/48));data[2*i+1]=0;}
        TRY(LabBlock(index,data));
        for(int i=0;i<480;++i){
            if(!isfinite(data[2*i]) || data[2*i+1]!=0)return E_FAIL;
            if(block>=10)energy+=double(data[2*i])*data[2*i];
        }
    }
    *db=10*log10(energy*32/4800);
    return S_OK;
}
