#include <initguid.h>
#include "apo.h"
#include <audioclient.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
using namespace phase;
#define CHECK(x) do { if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);exit(1);} } while(0)

#include "testformat.h"
// Supply just the chosen endpoint, never an arbitrary item from an enumeration.
// The collection stands in for the Windows topology. Its device and store are real.
struct SingleOutput final:IMMDeviceCollection {
    IMMDevice* device;
    LONG refs=1;
    explicit SingleOutput(IMMDevice* d):device(d){}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override{
        if(!out)return E_POINTER;
        *out=nullptr;
        constexpr GUID collectionId={0x0bd7a1be,0x7a1a,0x44db,{0x83,0x97,0xcc,0x53,0x92,0x38,0x7b,0x5e}};
        if(id!=IID_IUnknown && id!=collectionId)return E_NOINTERFACE;
        *out=this;AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override{return InterlockedDecrement(&refs);}
    HRESULT STDMETHODCALLTYPE GetCount(UINT* n) override{*n=1;return S_OK;}
    HRESULT STDMETHODCALLTYPE Item(UINT i,IMMDevice** out) override{
        if(i)return E_INVALIDARG;
        device->AddRef();*out=device;return S_OK;
    }
};
// Exercise the packaged class on the actual read-only endpoint. Inspect its
// notification requests locally, without subscribing to Windows or editing FX.
static void discover(IMMDevice* endpoint,bool hasProfile){
    SingleOutput devices(endpoint);
    IPropertyStore* properties=nullptr;
    CHECK(endpoint->OpenPropertyStore(STGM_READ,&properties)==S_OK);
    APOInitSystemEffects3 init{};
    init.APOInit={sizeof(init),ClassId};
    init.pDeviceCollection=&devices;
    init.pAPOEndpointProperties=properties;
    init.InitializeForDiscoveryOnly=TRUE;
    init.AudioProcessingMode={0x4780004e,0x7133,0x41d8,{0x8c,0x74,0x66,0x0d,0xad,0xd2,0xc0,0xee}};
    IAudioProcessingObject* p=nullptr;
    CHECK(CoCreateInstance(ClassId,nullptr,CLSCTX_INPROC_SERVER,BaseId,(void**)&p)==S_OK);
    CHECK(p->Initialize(sizeof(init),(BYTE*)&init)==S_OK);
    properties->Release();
    IAudioProcessingObjectNotifications* listener=nullptr;
    CHECK(p->QueryInterface(NotificationsId,(void**)&listener)==S_OK);
    APO_NOTIFICATION_DESCRIPTOR* subs=nullptr;DWORD n=0;
    CHECK(listener->GetApoNotificationRegistrationInfo(&subs,&n)==S_OK && n==2 && subs);
    CHECK(subs[0].type==APO_NOTIFICATION_TYPE_SYSTEM_EFFECTS_PROPERTY_CHANGE &&
          subs[0].audioSystemEffectsPropertyChange.propertyStoreContext==ClassId &&
          subs[0].audioSystemEffectsPropertyChange.device==endpoint);
    CHECK(subs[1].type==APO_NOTIFICATION_TYPE_ENDPOINT_PROPERTY_CHANGE &&
          subs[1].audioEndpointPropertyChange.device==endpoint);
    subs[0].audioSystemEffectsPropertyChange.device->Release();
    subs[1].audioEndpointPropertyChange.device->Release();
    CoTaskMemFree(subs);listener->Release();
    IAudioSystemEffects3* fx=nullptr;
    CHECK(p->QueryInterface(Effects3Id,(void**)&fx)==S_OK);
    AUDIO_SYSTEMEFFECT* list=nullptr;UINT count=0;
    CHECK(fx->GetControllableSystemEffectsList(&list,&count,nullptr)==S_OK && count==1 &&
          list && list->id==EqualizerId && !list->canSetState);
    CHECK(hasProfile || list->state==AUDIO_SYSTEMEFFECT_STATE_OFF);
    printf("PASS private Windows 11 discovery on selected endpoint, two notification requests, EQ %s\n",
        list->state==AUDIO_SYSTEMEFFECT_STATE_ON?"on":"off");
    CoTaskMemFree(list);fx->Release();
    IAudioProcessingObjectConfiguration* config=nullptr;
    CHECK(p->QueryInterface(ConfigId,(void**)&config)==S_OK);
    CHECK(config->LockForProcess(0,nullptr,0,nullptr)==E_UNEXPECTED);
    config->Release();p->Release();
    CHECK(devices.refs==1);
}
// Borrow the endpoint only for read-only queries. No stream is initialized or started.
static void probeEndpoint(IAudioProcessingObject*,IMMDevice*,bool,bool);
static void probeOutput(IAudioProcessingObject* effect,bool packaged=false){
    constexpr GUID CLSID_MMDeviceEnumerator={0xbcde0395,0xe52f,0x467c,{0x8e,0x3d,0xc4,0x57,0x92,0x91,0x69,0x2e}};
    constexpr GUID IID_IMMDeviceEnumerator={0xa95664d2,0x9614,0x4f35,{0xa7,0x46,0xde,0x8d,0xb6,0x36,0x17,0xe6}};
    IMMDeviceEnumerator* devices=nullptr;
    CHECK(CoCreateInstance(CLSID_MMDeviceEnumerator,nullptr,CLSCTX_INPROC_SERVER,
        IID_IMMDeviceEnumerator,(void**)&devices)==S_OK);
    IMMDevice* endpoint=nullptr;
    CHECK(devices->GetDefaultAudioEndpoint(eRender,eMultimedia,&endpoint)==S_OK);
    probeEndpoint(effect,endpoint,packaged,true);
    if(packaged){
        LPWSTR primary=nullptr;
        CHECK(endpoint->GetId(&primary)==S_OK);
        IMMDeviceCollection* outputs=nullptr;
        CHECK(devices->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&outputs)==S_OK);
        UINT count=0;CHECK(outputs->GetCount(&count)==S_OK);
        for(UINT i=0;i<count;++i){
            IMMDevice* other=nullptr;LPWSTR id=nullptr;
            CHECK(outputs->Item(i,&other)==S_OK);
            CHECK(other->GetId(&id)==S_OK);
            if(wcscmp(primary,id)!=0){
                IAudioProcessingObject* separate=nullptr;
                CHECK(CoCreateInstance(ClassId,nullptr,CLSCTX_INPROC_SERVER,BaseId,(void**)&separate)==S_OK);
                APOInitSystemEffects3 init{};init.APOInit={sizeof(init),ClassId};
                CHECK(separate->Initialize(sizeof(init),(BYTE*)&init)==S_OK);
                probeEndpoint(separate,other,true,false);
                separate->Release();
            }
            CoTaskMemFree(id);other->Release();
        }
        outputs->Release();CoTaskMemFree(primary);
    }
    endpoint->Release();devices->Release();
}
static void probeEndpoint(IAudioProcessingObject* effect,IMMDevice* endpoint,bool packaged,bool primary){
    constexpr PROPERTYKEY friendly={{0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}},14};
    IPropertyStore* names=nullptr;PROPVARIANT name{};
    if(SUCCEEDED(endpoint->OpenPropertyStore(STGM_READ,&names))){
        names->GetValue(friendly,&name);names->Release();
    }
    printf("%s output: %ls\n",primary?"Default":"Secondary",name.vt==VT_LPWSTR && name.pwszVal?name.pwszVal:L"(unnamed)");
    PropVariantClear(&name);
    IPropertyStore* settings=nullptr;
    bool hasProfile=false;
    HRESULT available=userStore(endpoint,STGM_READ,&settings);
    if(SUCCEEDED(available)){
        PROPVARIANT value{};
        auto hr=settings->GetValue(ProfileKey,&value);
        hasProfile=SUCCEEDED(hr) && value.vt==VT_BLOB;
        printf("Phase user store readable. Profile blob present: %s\n",hasProfile?"yes":"no");
        PropVariantClear(&value);settings->Release();
    }else printf("Phase user store unavailable on selected output (0x%08lX)\n",DWORD(available));
    if(packaged)discover(endpoint,hasProfile);
    IAudioClient3* client=nullptr;
    HRESULT query=endpoint->Activate(IID_IAudioClient3,CLSCTX_ALL,nullptr,(void**)&client);
    WAVEFORMATEX* mix=nullptr;
    UINT32 frames=0;
    if(SUCCEEDED(query))query=client->GetCurrentSharedModeEnginePeriod(&mix,&frames);
    if(client)client->Release();
    if(!primary && (FAILED(query) || !mix)){
        printf("SKIP secondary render: mixer unavailable (0x%08lX)\n",DWORD(query));
        CoTaskMemFree(mix);return;
    }
    CHECK(query==S_OK && mix);
    const unsigned rate=mix->nSamplesPerSec,ch=mix->nChannels;
    if(!primary && (rate<44100 || rate>192000 || ch>MaxChannels)){
        printf("SKIP secondary render: unsupported %u Hz, %u channels\n",rate,ch);
        CoTaskMemFree(mix);return;
    }
    CHECK(rate>=44100 && rate<=192000 && ch && ch<=MaxChannels && frames && frames<=rate);
    printf("Windows shared mix: %u Hz, %u channels, %u bits, %u frames (%.2f ms)\n",
           rate,ch,mix->wBitsPerSample,frames,1000.*frames/rate);
    Format format;
    format.f={FloatId,mix->nChannels,DWORD(mix->wBitsPerSample/8),mix->wBitsPerSample,float(mix->nSamplesPerSec),0};
    if(mix->wFormatTag==WAVE_FORMAT_EXTENSIBLE){
        CHECK(mix->cbSize>=sizeof(WAVEFORMATEXTENSIBLE)-sizeof(WAVEFORMATEX));
        auto ext=reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix);
        format.f.guidFormatType=ext->SubFormat;
        format.f.dwValidBitsPerSample=ext->Samples.wValidBitsPerSample;
        format.f.dwChannelMask=ext->dwChannelMask;
    }else CHECK(mix->wFormatTag==WAVE_FORMAT_IEEE_FLOAT);
    CoTaskMemFree(mix);
    IAudioMediaType* accepted=nullptr;
    CHECK(effect->IsInputFormatSupported(nullptr,&format,&accepted)==S_OK && accepted);
    accepted->Release();
    CHECK(effect->IsOutputFormatSupported(&format,&format,&accepted)==S_OK && accepted);
    accepted->Release();
    // All subsequent audio stays in our private instance, in
    // full mixer blocks. A volume change would also attenuate the 7 kHz pilot.
    IAudioProcessingObjectConfiguration* config=nullptr;
    IAudioProcessingObjectRT* rt=nullptr;
    ICurve* control=nullptr;
    CHECK(effect->QueryInterface(ConfigId,(void**)&config)==S_OK);
    CHECK(effect->QueryInterface(RtId,(void**)&rt)==S_OK);
    CHECK(effect->QueryInterface(CurveId,(void**)&control)==S_OK);
    APO_CONNECTION_DESCRIPTOR d{};d.u32Signature=APO_CONNECTION_DESCRIPTOR_SIGNATURE;
    d.pFormat=&format;d.u32MaxFrameCount=frames;
    auto desc=&d;
    CHECK(config->LockForProcess(1,&desc,1,&desc)==S_OK);
    auto data=static_cast<float*>(calloc(size_t(frames)*ch,sizeof(float)));
    CHECK(data);
    const double step=6.283185307179586*1000/rate;
    unsigned time=0;
    const int levels[]={0,-3,-9,-3,0};
    for(int db:levels){
        Profile p{db?1u:0u,0,{{1000,double(db),4}}};
        CHECK(control->SetCurve(&p)==S_OK);
        double low=0,high=0;
        const unsigned settle=(rate/10+frames-1)/frames;
        for(unsigned block=0;block<settle*2;block++){
            for(unsigned i=0;i<frames;i++){
                double t=(time+i)*step;
                data[ch*i]=float(.1*(sin(t)+sin(7*t)));
            }
            APO_CONNECTION_PROPERTY in{UINT_PTR(data),frames,BUFFER_VALID,APO_CONNECTION_PROPERTY_SIGNATURE};
            auto out=in;auto a=&in,b=&out;
            rt->APOProcess(1,&a,1,&b);
            CHECK(out.u32ValidFrameCount==frames && out.u32BufferFlags==BUFFER_VALID);
            for(unsigned i=0;i<frames;i++){
                for(unsigned c=1;c<ch;c++)CHECK(data[ch*i+c]==0);
                if(block<settle || (block-settle)*frames+i>=rate/10)continue;
                double t=(time+i)*step;
                low+=data[ch*i]*sin(t);
                high+=data[ch*i]*sin(7*t);
            }
            time+=frames;
        }
        double gain=20*log10(200*low/rate),pilot=20*log10(200*high/rate);
        printf("Target %+d dB: 1 kHz %+.3f dB, 7 kHz %+.3f dB\n",db,gain,pilot);
        CHECK(fabs(gain-db)<.05 && fabs(pilot)<.05);
    }
    // After the final return to flat, verify a whole in-place mixer block,
    // including channels that were silent during the two-tone measurement.
    const size_t samples=size_t(frames)*ch;
    for(size_t i=0;i<samples;++i)data[i]=float(int(i%127)-63)/128.f;
    APO_CONNECTION_PROPERTY dry{UINT_PTR(data),frames,BUFFER_VALID,APO_CONNECTION_PROPERTY_SIGNATURE};
    auto restored=dry;auto inputBlock=&dry,outputBlock=&restored;
    rt->APOProcess(1,&inputBlock,1,&outputBlock);
    CHECK(restored.u32ValidFrameCount==frames && restored.u32BufferFlags==BUFFER_VALID);
    for(size_t i=0;i<samples;++i)CHECK(data[i]==float(int(i%127)-63)/128.f);
    puts("PASS return to flat preserves every channel at the Windows mixer format");
    free(data);
    CHECK(config->UnlockForProcess()==S_OK);
    control->Release();rt->Release();config->Release();
    puts("PASS private processing at Windows mixer format and period, no stream opened");
}
static double response(Band b,double hz,unsigned rate) {
    double r=tan(3.141592653589793*hz/rate)/tan(3.141592653589793*b.hz/rate);
    if(b.kind!=Bell){
        // The analogue shelf at the warped pitch. The high one is the low one mirrored.
        if(b.kind==High)r=1/r;
        double a=pow(10.,b.db/40.),s=sqrt(a)*r/b.q;
        return 20*log10(a)+10*log10(((a-r*r)*(a-r*r)+s*s)/((1-a*r*r)*(1-a*r*r)+s*s));
    }
    double x=b.q*(r-1/r),g=pow(10.,b.db/20.);
    return 10*log10((x*x+g)/(x*x+1/g));
}
// Windows may wrap an APO inside its own object. Microsoft requires support.
struct Wrapper final:IUnknown {
    IUnknown* inner=nullptr;
    LONG refs=1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override{
        if(id!=IID_IUnknown)return inner->QueryInterface(id,out);
        *out=this;AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override{return InterlockedDecrement(&refs);}
};
static void aggregationCheck(IClassFactory* factory){
    Wrapper outer;
    void* wrong=&outer;
    CHECK(factory->CreateInstance(&outer,BaseId,&wrong)==E_NOINTERFACE && !wrong);
    CHECK(factory->CreateInstance(&outer,IID_IUnknown,(void**)&outer.inner)==S_OK && outer.inner && outer.refs==1);
    IUnknown* self=nullptr;
    CHECK(outer.inner->QueryInterface(IID_IUnknown,(void**)&self)==S_OK && self==outer.inner);
    self->Release();
    IAudioProcessingObject* p=nullptr;
    CHECK(outer.QueryInterface(BaseId,(void**)&p)==S_OK && outer.refs==2);
    // Every interface must lead back to the wrapper and to each other.
    const GUID offered[]={BaseId,RtId,ConfigId,EffectsId,Effects2Id,Effects3Id,NotificationsId,CurveId};
    for(const GUID& id:offered){
        IUnknown *part=nullptr,*whole=nullptr;
        CHECK(p->QueryInterface(id,(void**)&part)==S_OK);
        CHECK(part->QueryInterface(IID_IUnknown,(void**)&whole)==S_OK && whole==&outer);
        whole->Release();part->Release();
    }
    CHECK(outer.refs==2 && p->Initialize(0,nullptr)==S_OK);
    ICurve* control=nullptr;
    IAudioProcessingObjectConfiguration* config=nullptr;
    IAudioProcessingObjectRT* rt=nullptr;
    CHECK(p->QueryInterface(CurveId,(void**)&control)==S_OK);
    CHECK(p->QueryInterface(ConfigId,(void**)&config)==S_OK);
    CHECK(p->QueryInterface(RtId,(void**)&rt)==S_OK);
    Profile half{0,-6,{}};
    CHECK(control->SetCurve(&half)==S_OK);
    Format format;
    APO_CONNECTION_DESCRIPTOR d{};d.u32Signature=APO_CONNECTION_DESCRIPTOR_SIGNATURE;
    d.pFormat=&format;d.u32MaxFrameCount=64;
    auto desc=&d;
    CHECK(config->LockForProcess(1,&desc,1,&desc)==S_OK);
    float data[128];
    for(auto& s:data)s=.5f;
    APO_CONNECTION_PROPERTY in{UINT_PTR(data),64,BUFFER_VALID,APO_CONNECTION_PROPERTY_SIGNATURE};
    auto out=in;auto a=&in,b=&out;
    rt->APOProcess(1,&a,1,&b);
    for(float s:data)CHECK(fabs(s-.5*pow(10.,-.3))<1e-6);
    CHECK(config->UnlockForProcess()==S_OK);
    rt->Release();config->Release();control->Release();p->Release();
    CHECK(outer.refs==1 && outer.inner->Release()==0);
    puts("PASS COM aggregation, identity, processing and release inside another object");
}
// Pass a fresh editor export through a real Windows property store, with no
// endpoint registration. Keep expected coefficients independent of its bytes.
static void systemChecks(IClassFactory* factory,APOInitSystemEffects2& init,IPropertyStore* store,BLOB blob){
    auto create=[&](){
        IAudioProcessingObject* p=nullptr;
        CHECK(factory->CreateInstance(nullptr,BaseId,(void**)&p)==S_OK);return p;
    };
    // A disabled status is insufficient. Verify bit-exact audio as well.
    auto verifyFlat=[&](bool disabled){
        auto p=create();
        CHECK(p->Initialize(sizeof(init),reinterpret_cast<BYTE*>(&init))==S_OK);
        IAudioProcessingObjectConfiguration* config=nullptr;
        IAudioProcessingObjectRT* rt=nullptr;
        CHECK(p->QueryInterface(ConfigId,(void**)&config)==S_OK);
        CHECK(p->QueryInterface(RtId,(void**)&rt)==S_OK);
        if(disabled){
            ICurve* control=nullptr;
            CHECK(p->QueryInterface(CurveId,(void**)&control)==S_OK);
            Profile cut{0,-6,{}};
            CHECK(control->SetCurve(&cut)==E_ACCESSDENIED);
            control->Release();
        }
        Format format;
        APO_CONNECTION_DESCRIPTOR d{};d.u32Signature=APO_CONNECTION_DESCRIPTOR_SIGNATURE;
        d.pFormat=&format;d.u32MaxFrameCount=64;
        auto desc=&d;
        CHECK(config->LockForProcess(1,&desc,1,&desc)==S_OK);
        float signal[128]={.5f,-.25f},out[128]={};
        APO_CONNECTION_PROPERTY src{UINT_PTR(signal),64,BUFFER_VALID,APO_CONNECTION_PROPERTY_SIGNATURE};
        APO_CONNECTION_PROPERTY dst{UINT_PTR(out),0,BUFFER_INVALID,APO_CONNECTION_PROPERTY_SIGNATURE};
        auto a=&src,b=&dst;
        rt->APOProcess(1,&a,1,&b);
        CHECK(dst.u32BufferFlags==BUFFER_VALID && dst.u32ValidFrameCount==64 && !memcmp(signal,out,sizeof(out)));
        CHECK(config->UnlockForProcess()==S_OK);
        rt->Release();config->Release();p->Release();
    };
    auto discovery=[&](bool active,bool disabled=false){
        auto p=create();
        init.InitializeForDiscoveryOnly=TRUE;
        CHECK(p->Initialize(sizeof(init),reinterpret_cast<BYTE*>(&init))==S_OK);
        IAudioSystemEffects2* fx=nullptr;
        CHECK(p->QueryInterface(Effects2Id,(void**)&fx)==S_OK);
        GUID* ids=nullptr;UINT count=99;
        CHECK(fx->GetEffectsList(&ids,&count,nullptr)==S_OK);
        if(active)CHECK(count==1 && ids && *ids==EqualizerId);
        else CHECK(!count && !ids);
        CoTaskMemFree(ids);
        IAudioProcessingObjectConfiguration* config=nullptr;
        CHECK(p->QueryInterface(ConfigId,(void**)&config)==S_OK);
        CHECK(config->LockForProcess(0,nullptr,0,nullptr)==E_UNEXPECTED);
        config->Release();fx->Release();p->Release();
        init.InitializeForDiscoveryOnly=FALSE;
        if(!active)verifyFlat(disabled);
    };
    auto install=[&](BLOB b){
        PROPVARIANT value{};
        value.vt=VT_BLOB;value.blob=b;
        CHECK(store->SetValue(ProfileKey,value)==S_OK);
    };
    auto p=create();
    auto data=reinterpret_cast<BYTE*>(&init);
    CHECK(p->Initialize(sizeof(init)-1,data)==E_INVALIDARG);
    init.APOInit.clsid=BaseId;
    CHECK(p->Initialize(sizeof(init),data)==APOERR_INVALID_APO_CLSID);
    init.APOInit.clsid=ClassId;
    APOInitSystemEffects legacy{};
    legacy.APOInit={sizeof(legacy),ClassId};
    CHECK(p->Initialize(sizeof(legacy),reinterpret_cast<BYTE*>(&legacy))==S_OK);
    p->Release();

    discovery(false);
    install({blob.cbSize-1,blob.pBlobData});discovery(false);
    blob.pBlobData[3]='2';install(blob);discovery(false);blob.pBlobData[3]='1';
    BYTE bad[MaxProfileBytes];memcpy(bad,blob.pBlobData,blob.cbSize);
    bad[4]=MaxBands+1;install({blob.cbSize,bad});discovery(false);
    bad[4]=4;double nan=NAN;memcpy(bad+24,&nan,8);
    install({blob.cbSize,bad});discovery(false);
    install(blob);discovery(true);
    init.AudioProcessingMode=RawMode;discovery(false,true);
    init.AudioProcessingMode={};
    PROPVARIANT off{};off.vt=VT_UI4;off.ulVal=ENDPOINT_SYSFX_DISABLED;
    CHECK(store->SetValue(PKEY_AudioEndpoint_Disable_SysFx,off)==S_OK);
    discovery(false,true);
    off.ulVal=ENDPOINT_SYSFX_ENABLED;
    CHECK(store->SetValue(PKEY_AudioEndpoint_Disable_SysFx,off)==S_OK);
    discovery(true);
    puts("PASS system initialization, discovery, bit-exact fallback for invalid profiles, RAW and disabled effects");
}
// Exercise the staged DLL through COM with a temporary, thread-local registration.
// The test only runs in its own process and never registers an effect system-wide.
static void activationCheck(bool probe){
    wchar_t manifest[MAX_PATH],expected[MAX_PATH],loaded[MAX_PATH];
    auto full=[](const wchar_t* file,wchar_t* result){
        DWORD size=GetFullPathNameW(file,MAX_PATH,result,nullptr);
        CHECK(size && size<MAX_PATH);
    };
    full(L"TestActivation.manifest",manifest);
    full(L"PhaseAudio.dll",expected);
    ACTCTXW ctx{};ctx.cbSize=sizeof(ctx);ctx.lpSource=manifest;
    HANDLE context=CreateActCtxW(&ctx);CHECK(context!=INVALID_HANDLE_VALUE);
    IAudioProcessingObject* p=nullptr;
    auto create=[&](){return CoCreateInstance(ClassId,nullptr,CLSCTX_INPROC_SERVER,BaseId,(void**)&p);};
    CHECK(create()==REGDB_E_CLASSNOTREG);
    for(int pass=0;pass<2;pass++){
        ULONG_PTR cookie=0;
        CHECK(ActivateActCtx(context,&cookie));
        CHECK(create()==S_OK);
        auto dll=GetModuleHandleW(expected);
        CHECK(dll && GetModuleFileNameW(dll,loaded,MAX_PATH) && !_wcsicmp(loaded,expected));
        APO_REG_PROPERTIES* props=nullptr;
        CHECK(p->GetRegistrationProperties(&props)==S_OK && props->clsid==ClassId);
        CHECK(props->Flags==15 && props->u32MajorVersion==0 && props->u32MinorVersion==1);
        CoTaskMemFree(props);
        APOInitSystemEffects3 init{};
        init.APOInit={sizeof(init),ClassId};
        CHECK(p->Initialize(sizeof(init),(BYTE*)&init)==S_OK);
        if(probe)probeOutput(p,true);
        p->Release();p=nullptr;
        CHECK(DeactivateActCtx(0,cookie));
        CoFreeUnusedLibrariesEx(0,0);
        CHECK(!GetModuleHandleW(expected));
        CHECK(create()==REGDB_E_CLASSNOTREG);
    }
    ReleaseActCtx(context);
    puts("PASS private COM activation, unload and absence after deactivation, twice");
}
int main(int argc,char** argv){
    CHECK(argc==2 || (argc==3 && !strcmp(argv[2],"--probe-output")));
    CHECK(SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)));
    if(!strcmp(argv[1],"--activation")){activationCheck(argc==3);CoUninitialize();return 0;}
    BYTE payload[MaxProfileBytes+1];
    FILE* file=fopen(argv[1],"rb");CHECK(file);
    size_t size=fread(payload,1,sizeof(payload),file);fclose(file);
    CHECK(size==16+24*4);
    auto module=LoadLibraryExW(L"PhaseAudio.dll",nullptr,LOAD_LIBRARY_SEARCH_APPLICATION_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    CHECK(module);
    auto open=(decltype(&DllGetClassObject))GetProcAddress(module,"DllGetClassObject");
    auto unload=(decltype(&DllCanUnloadNow))GetProcAddress(module,"DllCanUnloadNow");
    CHECK(open && unload && unload()==S_OK);
    IClassFactory* factory=nullptr;
    CHECK(open(ClassId,IID_IClassFactory,(void**)&factory)==S_OK);
    aggregationCheck(factory);
    IAudioProcessingObject* effect=nullptr;
    CHECK(factory->CreateInstance(nullptr,BaseId,(void**)&effect)==S_OK);
    APOInitSystemEffects2 init{};
    init.APOInit={sizeof(init),ClassId};
    IPropertyStore* store=nullptr;
    CHECK(PSCreateMemoryPropertyStore(IID_IPropertyStore,(void**)&store)==S_OK);
    init.pAPOSystemEffectsProperties=store;
    systemChecks(factory,init,store,{ULONG(size),payload});
    CHECK(effect->Initialize(sizeof(init),reinterpret_cast<BYTE*>(&init))==S_OK);
    IAudioProcessingObjectRT* rt=nullptr;
    IAudioProcessingObjectConfiguration* config=nullptr;
    ICurve* control=nullptr;
    CHECK(effect->QueryInterface(RtId,(void**)&rt)==S_OK);
    CHECK(effect->QueryInterface(ConfigId,(void**)&config)==S_OK);
    CHECK(effect->QueryInterface(CurveId,(void**)&control)==S_OK);
    CHECK(unload()==S_FALSE && effect->Initialize(0,nullptr)==APOERR_ALREADY_INITIALIZED);
    APO_REG_PROPERTIES* props=nullptr;
    CHECK(effect->GetRegistrationProperties(&props)==S_OK && props->clsid==ClassId);
    CoTaskMemFree(props);
    Format format;
    APO_CONNECTION_DESCRIPTOR descriptor{};
    descriptor.u32Signature=APO_CONNECTION_DESCRIPTOR_SIGNATURE;
    descriptor.pFormat=&format;descriptor.u32MaxFrameCount=480;
    auto desc=&descriptor;
    auto lock=[&](){return config->LockForProcess(1,&desc,1,&desc);};
    format.f.dwValidBitsPerSample=16;
    IAudioMediaType* result=&format;
    CHECK(effect->IsInputFormatSupported(nullptr,&format,&result)==APOERR_FORMAT_NOT_SUPPORTED && result==&format);
    CHECK(effect->IsOutputFormatSupported(nullptr,nullptr,&result)==E_POINTER && result==&format);
    CHECK(FAILED(lock()));
    format.f.dwValidBitsPerSample=32;
    Format other;
    other.f.fFramesPerSecond=44100;
    CHECK(effect->IsOutputFormatSupported(&format,&other,&result)==S_FALSE && result==&format);
    result->Release();
    auto mismatch=descriptor;mismatch.pFormat=&other;
    auto otherDesc=&mismatch;
    CHECK(config->LockForProcess(1,&desc,1,&otherDesc)==APOERR_INVALID_CONNECTION_FORMAT);
    float input[480*8]={}, output[480*8]={};
    APO_CONNECTION_PROPERTY src{UINT_PTR(input),480,BUFFER_VALID,APO_CONNECTION_PROPERTY_SIGNATURE},dst{UINT_PTR(output),0,BUFFER_INVALID,APO_CONNECTION_PROPERTY_SIGNATURE};
    auto a=&src,b=&dst;
    auto run=[&](){rt->APOProcess(1,&a,1,&b);};
    Profile flat{},bad{1,0,{{1000,NAN,1}}};
    CHECK(FAILED(control->SetCurve(&bad)));
    Profile excessive{0,MostVolume+.1,{}};
    CHECK(FAILED(control->SetCurve(&excessive)));
    IAudioSystemEffects2* fx=nullptr;
    CHECK(effect->QueryInterface(Effects2Id,(void**)&fx)==S_OK);
    HANDLE changed=CreateEventW(nullptr,FALSE,FALSE,nullptr);CHECK(changed);
    GUID* ids=nullptr;UINT count=0;
    CHECK(fx->GetEffectsList(&ids,&count,changed)==S_OK && count==1 && *ids==EqualizerId);
    CoTaskMemFree(ids);
    CHECK(control->SetCurve(&flat)==S_OK && WaitForSingleObject(changed,0)==WAIT_OBJECT_0);
    CHECK(fx->GetEffectsList(&ids,&count,nullptr)==S_OK && !count && !ids);
    CloseHandle(changed);fx->Release();
    CHECK(lock()==S_OK && FAILED(lock()));
    src.u32ValidFrameCount=481;run();CHECK(dst.u32BufferFlags==BUFFER_INVALID);
    src.u32ValidFrameCount=480;
    for(int i=0;i<960;i++)input[i]=.25f;
    run();CHECK(!memcmp(input,output,960*sizeof(float)));
    input[0]=NAN;input[1]=INFINITY;run();
    CHECK(output[0]==0 && output[1]==0 && output[2]==.25f);
    input[0]=input[1]=.25f;
    src.u32BufferFlags=BUFFER_SILENT;run();
    CHECK(dst.u32BufferFlags==BUFFER_SILENT && output[2]==0);
    src.u32BufferFlags=BUFFER_VALID;
    Profile cut{0,-12,{}};
    CHECK(control->SetCurve(&cut)==S_OK && control->SetCurve(&flat)==S_OK && control->SetCurve(&cut)==S_OK);
    float last=.25f;
    for(int n=0;n<2;n++){
        run();
        for(int i=0;i<960;i+=2){CHECK(fabs(last-output[i])<.00021);last=output[i];}
    }
    CHECK(fabs(last-.25*pow(10.,-.6))<1e-6);
    // Reverse away from unity after 300 frames. The next sample must turn
    // back, not finish the original 960-frame fade or start a new one.
    Profile third{0,-6,{}};
    auto ramp=[&](unsigned frames,int from,int direction){
        src.u32ValidFrameCount=frames;run();
        CHECK(dst.u32BufferFlags==BUFFER_VALID && dst.u32ValidFrameCount==frames);
        for(unsigned i=0;i<frames;++i){
            const double weight=(from+direction*(int(i)+1))/960.;
            const double expected=.25*(pow(10.,-.6)*(1-weight)+weight);
            CHECK(fabs(output[2*i]-expected)<1e-7 && output[2*i+1]==output[2*i]);
        }
    };
    CHECK(control->SetCurve(&flat)==S_OK);ramp(300,0,1);
    CHECK(control->SetCurve(&cut)==S_OK);ramp(100,300,-1);
    CHECK(control->SetCurve(&third)==S_OK);ramp(50,200,-1);
    CHECK(control->SetCurve(&flat)==S_OK);ramp(400,150,1);ramp(410,550,1);
    ramp(480,960,0); // No stale third plan after the second reversal.
    CHECK(control->SetCurve(&cut)==S_OK);ramp(200,960,-1);
    CHECK(control->SetCurve(&third)==S_OK);ramp(280,760,-1);ramp(480,480,-1);
    run();run();CHECK(fabs(output[958]-.25*pow(10.,-.3))<1e-7);
    puts("PASS sample-accurate mid-fade reversals, superseded and deferred requests");
    CHECK(config->UnlockForProcess()==S_OK);
    // The two banks must also blend a filter change, not just a volume ramp.
    CHECK(control->SetCurve(&flat)==S_OK && lock()==S_OK);
    Profile notch{1,0,{{1000,-12,1}}};
    CHECK(control->SetCurve(&notch)==S_OK);
    for(int n=0;n<4;++n){
        for(int i=0;i<480;++i){
            input[2*i]=float(.5*sin(6.283185307179586*i/48.));
            input[2*i+1]=0;
        }
        run();
        for(int i=0;i<480;i++){
            const float prev=i?output[2*(i-1)]:0;
            CHECK(fabs(output[2*i]-prev)<.067 && output[2*i+1]==0);
        }
    }
    CHECK(fabs(output[24]-.5*pow(10.,-.6))<1e-5);
    input[10]=NAN;input[12]=INFINITY;run();
    for(float x:output)CHECK(isfinite(x));
    CHECK(fabs(output[958])>1e-4);
    CHECK(effect->Reset()==S_OK);
    src.u32BufferFlags=BUFFER_SILENT;run();
    CHECK(dst.u32BufferFlags==BUFFER_SILENT);
    src.u32BufferFlags=BUFFER_VALID;
    CHECK(config->UnlockForProcess()==S_OK);
    puts("PASS invalid sample recovery and reset without stale filter history");
    puts("PASS live filter change on a 1 kHz tone");
    // A boost past full scale. The tone must settle at full scale as a clean tone, with
    // the quiet channel turned down by the same amount and nothing over the top on the way.
    Profile boost{1,0,{{1000,6,1}}};
    CHECK(control->SetCurve(&boost)==S_OK && lock()==S_OK);
    const auto tone=[&](int block,double left,double right){
        for(int i=0;i<480;i++){
            const double s=sin(6.283185307179586*(480*block+i)/48);
            input[2*i]=float(left*s);input[2*i+1]=float(right*s);
        }
        run();
        for(int i=0;i<960;i++)CHECK(fabs(output[i])<=1);
    };
    for(int block=0;block<50;++block)tone(block,.9,.09);
    for(int i=0;i<480;i++){
        const double s=sin(6.283185307179586*i/48);
        const double top=output[24];
        CHECK(top>.98 && fabs(output[2*i]-top*s)<1e-3 && fabs(output[2*i+1]-.1*top*s)<1e-4);
    }
    // Once the loud part ends, the whole boost comes back.
    for(int block=0;block<250;++block)tone(block,.25,.25);
    CHECK(fabs(output[24]-.25*pow(10.,.3))<1e-5);
    // Turning the EQ off while it works must not jump, and must end bit for bit.
    for(int block=0;block<50;++block)tone(block,.9,.9);
    CHECK(control->SetCurve(&flat)==S_OK);
    last=output[958];
    for(int block=0;block<250;++block){
        tone(block,.9,.9);
        for(int i=0;i<960;i+=2){CHECK(fabs(output[i]-last)<.14);last=output[i];}
    }
    CHECK(!memcmp(input,output,960*sizeof(float)));
    for(int i=0;i<960;i++)input[i]=i&1?1.5f:-1.25f;
    run();CHECK(!memcmp(input,output,960*sizeof(float)));
    CHECK(config->UnlockForProcess()==S_OK);
    puts("PASS limiter keeps boosts under full scale, holds a steady tone, recovers and leaves flat sound alone");
    // The most anyone can ask for: full volume, then a full boost on top of it.
    Profile most[]={{0,MostVolume,{}},{1,MostVolume,{{1000,12,1}}}};
    for(const Profile& p:most){
        CHECK(control->SetCurve(&p)==S_OK && lock()==S_OK);
        for(int block=0;block<50;++block)tone(block,.9,.09);
        for(int i=0;i<480;i++){
            const double s=sin(6.283185307179586*i/48),top=output[24];
            CHECK(top>.98 && fabs(output[2*i]-top*s)<1e-3 && fabs(output[2*i+1]-.1*top*s)<1e-4);
        }
        // Quiet sound still gets the whole boost.
        const double boosted=p.count?24:12;
        for(int block=0;block<250;++block)tone(block,.03,.03);
        CHECK(fabs(output[24]-.03*pow(10.,boosted/20))<1e-4);
        CHECK(config->UnlockForProcess()==S_OK);
    }
    // A made-up loud mix with a drum, at each volume. What is left after the best match to the
    // boosted music is the damage, beside the damage from simply cutting off the tops.
    const double volumes[]={3,6,9,12};
    for(double db:volumes){
        Engine loud{};
        Profile p{0,db,{}};
        CHECK(loud.init(48000,1,p));
        double in2=0,limited=0,limited2=0,cut_=0,cut2=0;
        for(int n=0;n<48000*6;++n){
            const double t=n/48000.,beat=fmod(t,.5),w=6.283185307179586;
            const double x=.33*sin(w*55*t)+.16*sin(w*220*t)+.12*sin(w*660*t+1)+.08*sin(w*1500*t+2)+.06*sin(w*4100*t)+
                .25*exp(-beat*18)*sin(w*80*beat);
            const float from=float(x);
            float to;
            loud.process(&from,&to,1);
            CHECK(fabs(to)<=1);
            if(n<48000)continue;
            const double clipped=fmax(-1,fmin(1,x*pow(10.,db/20)));
            in2+=x*x;limited+=x*to;limited2+=double(to)*to;cut_+=x*clipped;cut2+=clipped*clipped;
        }
        const auto damage=[&](double with,double own){const double like=with*with/in2;return 10*log10((own-like)/like);};
        const double after=damage(limited,limited2),without=damage(cut_,cut2);
        printf("a loud mix at %+.0f dB: limiter %.1f dB, plain clipping %.1f dB, heard %.1f dB louder\n",db,after,without,10*log10(limited2/in2));
        CHECK(db<9 || after<without-6);
    }
    puts("PASS full volume and a full boost together stay clean and under full scale");
    // A control burst A -> B -> A before the next render must sound identical
    // to uninterrupted A. A narrow bass filter exposes a cold restart.
    Profile bass{1,0,{{40,-9,6}}};
    CHECK(control->SetCurve(&bass)==S_OK && lock()==S_OK);
    Engine reference{};
    CHECK(reference.init(48000,2,bass));
    float steady[960];
    for(int block=0;block<64;++block){
        for(int i=0;i<480;i++){
            input[2*i]=float(.25*sin(6.283185307179586*(480*block+i)/1200.));
            input[2*i+1]=input[2*i]*.5f;
        }
        if(block==50){
            CHECK(control->SetCurve(&flat)==S_OK && control->SetCurve(&bass)==S_OK);
        }
        if(block==51)CHECK(control->SetCurve(&flat)==S_OK);
        if(block==52)CHECK(control->SetCurve(&bass)==S_OK);
        if(block==55){bass.trim=-6;CHECK(control->SetCurve(&bass)==S_OK);}
        reference.process(input,steady,480);
        run();
        for(int i=0;i<480;++i){
            const int frame=(block-55)*480+i+1;
            double weight=frame<=0?0.:frame>=960?1.:double(frame)/960;
            double gain=1+weight*(pow(10.,-.3)-1);
            const double dry=block==51?(i+1)/960.:block==52?(479-i)/960.:0.;
            for(int c=0;c<2;c++){
                const int k=2*i+c;
                CHECK(fabs(output[k]-((1-dry)*gain*steady[k]+dry*input[k]))<1e-6);
            }
        }
    }
    CHECK(config->UnlockForProcess()==S_OK);
    puts("PASS cancelled A/B switch, mid-fade reversal and gain-only fade preserve bass history");
    puts("PASS COM lifecycle, format rejection, bounds, bypass and 20 ms gain transition");
    // Flood the controller faster than the fade completes. Coalesce edits
    // inside the effect, then verify the last value and every sample in between.
    const unsigned channels[]={1,6,8};
    for(auto ch:channels){
        format.f.dwSamplesPerFrame=ch;
        format.f.dwChannelMask=ch==1?4:ch==6?0x3f:0x63f;
        CHECK(control->SetCurve(&flat)==S_OK && lock()==S_OK);
        src.u32ValidFrameCount=127;
        for(unsigned i=0;i<127*ch;i++)input[i]=float((i%ch)+1)/16;
        float previous=input[0];
        Profile latest{};
        for(int block=0;block<224;block++){
            if(block<200)latest.trim=-.05*(block+1);
            CHECK(control->SetCurve(&latest)==S_OK);
            run();
            CHECK(dst.u32BufferFlags==BUFFER_VALID && dst.u32ValidFrameCount==127);
            for(unsigned i=0;i<127;i++){
                float first=output[i*ch];
                CHECK(first<=previous && previous-first<.00001);
                for(unsigned c=1;c<ch;c++)CHECK(fabs(output[i*ch+c]-first*(c+1))<1e-6);
                previous=first;
            }
        }
        CHECK(fabs(previous-.0625*pow(10.,-.5))<1e-7);
        // Discontinuity with a fade in progress and a newer edit waiting.
        CHECK(control->SetCurve(&cut)==S_OK);run();
        CHECK(control->SetCurve(&flat)==S_OK && effect->Reset()==S_OK);run();
        CHECK(!memcmp(input,output,127*ch*sizeof(float)));
        CHECK(config->UnlockForProcess()==S_OK);
    }
    format.f.dwSamplesPerFrame=2;format.f.dwChannelMask=3;
    puts("PASS rapid edits, last value, reset during transition, mono, 5.1 and 7.1");
    Profile curve{4,0,{{60,4,.75},{320,-2,1},{3200,1,.9},{10500,3,.6}}};
    // Load an independent instance from the editor profile, never SetCurve.
    control->Release();config->Release();rt->Release();effect->Release();
    CHECK(factory->CreateInstance(nullptr,BaseId,(void**)&effect)==S_OK);
    CHECK(effect->Initialize(sizeof(init),reinterpret_cast<BYTE*>(&init))==S_OK);
    store->Release();factory->Release();
    CHECK(effect->QueryInterface(RtId,(void**)&rt)==S_OK);
    CHECK(effect->QueryInterface(ConfigId,(void**)&config)==S_OK);
    CHECK(effect->QueryInterface(CurveId,(void**)&control)==S_OK);
    unsigned rates[]={44100,48000,96000,192000};
    int frequencies[]={20,60,200,320,500,1000,3200,6000,10500,16000,20000};
    double error=0;
    for(auto rate:rates){
        format.f.fFramesPerSecond=float(rate);
        for(auto hz:frequencies){
            CHECK(lock()==S_OK);
            double sum=0;
            for(unsigned n=0;n<rate;){
                unsigned count=rate-n<137?rate-n:137;
                src.u32ValidFrameCount=count;
                for(unsigned i=0;i<count;i++){
                    input[2*i]=float(.5*sin(6.283185307179586*hz*(n+i)/rate));
                    input[2*i+1]=0;
                }
                run();CHECK(dst.u32ValidFrameCount==count && dst.u32BufferFlags==BUFFER_VALID);
                for(unsigned i=0;i<count;i++){
                    CHECK(output[2*i+1]==0);
                    if(n+i>=rate/2)sum+=double(output[2*i])*output[2*i];
                }
                n+=count;
            }
            double want=curve.trim;
            for(unsigned i=0;i<curve.count;i++)want+=response(curve.bands[i],hz,rate);
            double diff=fabs(10*log10(sum*16/rate)-want);
            CHECK(diff<.01);error=fmax(error,diff);
            CHECK(config->UnlockForProcess()==S_OK);
        }
    }
    printf("PASS 44 stereo tests, 44.1-192 kHz, no channel bleed, max error %.7f dB\n",error);
    // The same for shelves, loaded from bytes as Windows delivers them.
    error=0;
    Profile shelves{3,0,{{105,6,.7,Low},{1000,-3,1,Bell},{8000,-9,.5,High}}};
    BYTE packed[MaxProfileBytes];
    const unsigned packedSize=pack(shelves,packed);
    CHECK(packedSize==16+25*3 && !memcmp(packed,"PEQ2",4));
    Profile back;
    CHECK(unpack(back,packed,packedSize) && back.count==3 && back.bands[0].kind==Low && back.bands[1].kind==Bell && back.bands[2].kind==High);
    CHECK(!unpack(back,packed,packedSize-1) && !unpack(back,packed,16+24*3));
    packed[packedSize-1]=3;Plan refused;
    CHECK(unpack(back,packed,packedSize) && !prepare(refused,back,48000)); // A kind from a newer version.
    packed[packedSize-1]=packed[packedSize-3]=0;CHECK(!unpack(back,packed,packedSize)); // Bells belong in version 1.
    Profile plainBells=shelves;for(auto& b:plainBells.bands)b.kind=Bell;
    CHECK(pack(plainBells,packed)==16+24*3 && !memcmp(packed,"PEQ1",4));
    // Only the kind changes here. The engine once took that for no change and kept the old sound.
    format.f.fFramesPerSecond=48000;
    CHECK(control->SetCurve(&plainBells)==S_OK && lock()==S_OK && control->SetCurve(&shelves)==S_OK);
    src.u32ValidFrameCount=480;
    for(int block=0;block<100;++block){
        for(int i=0;i<480;i++)input[2*i]=input[2*i+1]=float(.1*sin(6.283185307179586*(480*block+i)/2400.));
        run();
    }
    double strongest=0;
    for(int i=0;i<480;i++)strongest=fmax(strongest,fabs(output[2*i]));
    CHECK(strongest>.17 && config->UnlockForProcess()==S_OK); // 20 Hz. The bell leaves it near .1.
    CHECK(control->SetCurve(&shelves)==S_OK);
    for(auto rate:rates){
        format.f.fFramesPerSecond=float(rate);
        for(auto hz:frequencies){
            CHECK(lock()==S_OK);
            double sum=0;
            for(unsigned n=0;n<rate;){
                const unsigned count=rate-n<137?rate-n:137;
                src.u32ValidFrameCount=count;
                for(unsigned i=0;i<count;i++)input[2*i]=input[2*i+1]=float(.25*sin(6.283185307179586*hz*(n+i)/rate));
                run();
                for(unsigned i=0;i<count;i++)if(n+i>=rate/2)sum+=double(output[2*i])*output[2*i];
                n+=count;
            }
            double want=0;
            for(unsigned i=0;i<shelves.count;i++)want+=response(shelves.bands[i],hz,rate);
            const double diff=fabs(10*log10(sum*64/rate)-want);
            CHECK(diff<.01);error=fmax(error,diff);
            CHECK(config->UnlockForProcess()==S_OK);
        }
    }
    printf("PASS bass and treble shelves at the same rates, max error %.7f dB\n",error);
    Profile ten{10,-12,{}};
    for(int i=0;i<10;i++)ten.bands[i]={30.*(1<<i),i%2?2.:-2.,.75};
    CHECK(control->SetCurve(&ten)==S_OK);
    format.f.fFramesPerSecond=48000;
    CHECK(lock()==S_OK);
    src.u32ValidFrameCount=480;
    dst.pBuffer=src.pBuffer;
    LARGE_INTEGER start,end,tick;
    QueryPerformanceFrequency(&tick);QueryPerformanceCounter(&start);
    for(int i=0;i<3000;i++){
        for(unsigned k=0;k<960;k++)input[k]=float(k%11)/16;
        run();
        CHECK(isfinite(input[10]));
    }
    QueryPerformanceCounter(&end);
    printf("10 bands stereo, 480 frames, mean %.2f us per 10 ms block including input generation\n",
        (end.QuadPart-start.QuadPart)*1e6/tick.QuadPart/3000);
    src.u32BufferFlags=BUFFER_SILENT;run();CHECK(dst.u32BufferFlags==BUFFER_VALID);
    for(int i=0;i<200;i++)run();
    CHECK(dst.u32BufferFlags==BUFFER_SILENT);
    CHECK(config->UnlockForProcess()==S_OK);
    if(argc==3)probeOutput(effect);
    control->Release();config->Release();rt->Release();effect->Release();
    CHECK(unload()==S_OK);FreeLibrary(module);
    CoUninitialize();
    puts("PASS in-place processing, silence tail and unload");
}
