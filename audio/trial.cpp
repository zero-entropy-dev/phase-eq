// Lab only. The default test is entirely in memory. The opt-in guest trial
// addresses the attached SYSVAD speaker explicitly, never a default output.
#include <initguid.h>
#include "apo.h"
#include <audioclient.h>
#include <cfgmgr32.h>
#include <stdio.h>
#include <stdlib.h>
using namespace phase;
extern "C" HRESULT LabOpen(const wchar_t*);
extern "C" HRESULT LabWrite(unsigned,BYTE*,ULONG);
extern "C" HRESULT LabBlock(unsigned,float*);
extern "C" HRESULT LabClose();

// Optional synchronous callback on the lab editor's STA, never in APOProcess.
using EditorStep=HRESULT (__stdcall *)(unsigned);
constexpr int cuts[]={0,-3,-9,-3,0};
constexpr double tau=6.283185307179586;
struct Setting {
    char magic[4]={'P','E','Q','1'};
    UINT32 count=0;
    double preamp=0;
    struct {double hz,db,q;} bell{1000,0,4};
    explicit Setting(int db){count=db?1:0;bell.db=db;}
    BYTE* bytes(){return reinterpret_cast<BYTE*>(this);}
    ULONG size()const{return count?40:16;}
};
static_assert(sizeof(Setting)==40);
static float stimulus(unsigned frame,unsigned rate,unsigned pilot){
    const double t=tau*(frame%rate)/rate;
    return float(.06*(sin(t*1000)+sin(t*pilot)));
}

// Read the host-pin WAV, not SYSVAD's simulated loopback. A fixed channel
// gain cancels in the ratio. A broadband volume dip cannot mimic a bell.
// Relative mode is for a real output with other vendor effects in the chain.
// Each channel's first flat second is its zero, with a wider tolerance.
constexpr int heldCut[]={-9,-9,-9,-9,-9},level[]={0,0,0,0,0};
static bool measure(const BYTE* wav,size_t bytes,unsigned pilot,bool report,const int* want=cuts,bool relative=false){
    if(bytes<44 || memcmp(wav,"RIFF",4) || memcmp(wav+8,"WAVE",4))return false;
    auto u32=[](const BYTE* p){DWORD v;memcpy(&v,p,4);return v;};
    if(size_t(u32(wav+4))+8!=bytes)return false;
    WAVEFORMATEXTENSIBLE format{};
    auto& f=format.Format;
    const BYTE* audio=nullptr;
    size_t length=0;
    for(size_t i=12;i+8<=bytes;){
        size_t n=u32(wav+i+4);
        if(n>bytes-i-8)return false;
        if(!memcmp(wav+i,"fmt ",4)){
            if(f.wFormatTag || n<16 || n>sizeof(format))return false;
            memcpy(&format,wav+i+8,n);
            if(f.wFormatTag==WAVE_FORMAT_EXTENSIBLE){
                if(n!=sizeof(format) || f.cbSize!=22)return false;
                GUID pcm=FloatId;pcm.Data1=WAVE_FORMAT_PCM;
                if(format.SubFormat==FloatId)f.wFormatTag=WAVE_FORMAT_IEEE_FLOAT;
                else if(format.SubFormat==pcm)f.wFormatTag=WAVE_FORMAT_PCM;
                else return false;
            }
        }else if(!memcmp(wav+i,"data",4)){
            if(audio)return false;
            audio=wav+i+8;length=n;
        }
        i+=8+n+(n&1);
    }
    const unsigned rate=f.nSamplesPerSec,step=f.nBlockAlign,b=f.wBitsPerSample/8;
    const bool fp=f.wFormatTag==WAVE_FORMAT_IEEE_FLOAT;
    if(!audio || !step || length%step || f.nChannels<2 || f.nChannels>8 || step!=b*f.nChannels ||
       f.wBitsPerSample!=8*b || rate<44100 || rate>192000 || rate%10 ||
       (fp?b!=4:(f.wFormatTag!=WAVE_FORMAT_PCM || b<2 || b>4)))return false;
    // Find the pilot independently of leading silence. Verify four central
    // 100 ms windows of each one-second step on both front channels.
    const unsigned span=rate/10;
    int start=-1;
    double sum[5]={},zero[2]={};
    bool pass=true;
    for(unsigned w=0;(size_t(w)+1)*span<=length/step;++w){
        int rel=int(w)-start;
        if(start>=0 && (rel%10<4 || rel%10>7))continue;
        double x[2]={},y[2]={},u[2]={},v[2]={},energy[2]={};
        for(unsigned i=0;i<span;i++){
            double t=tau*i/rate;
            for(unsigned c=0;c<2;c++){
                const BYTE* p=audio+(size_t(w)*span+i)*step+c*b;
                double s;
                if(fp){float value;memcpy(&value,p,4);s=value;}
                else{INT32 value=0;memcpy(reinterpret_cast<BYTE*>(&value)+4-b,p,b);s=value/2147483648.;}
                if(!isfinite(s) || fabs(s)>=1)return false;
                x[c]+=s*cos(t*1000);y[c]+=s*sin(t*1000);
                u[c]+=s*cos(t*pilot);v[c]+=s*sin(t*pilot);
                energy[c]+=s*s;
            }
        }
        if(start<0){
            if(hypot(u[0],v[0])<span*.0005)continue;
            start=int(w);continue;
        }
        for(unsigned c=0;c<2;c++){
            double tone=hypot(x[c],y[c]),ref=hypot(u[c],v[c]);
            if(ref<span*.0005 || tone<=0 || 2*(tone*tone+ref*ref)<.98*span*energy[c]){
                if(report && relative)printf("Test tones missing or mixed with other sound at %.1f s\n",rel/10.);
                return false;
            }
            double db=20*log10(tone/ref);
            if(relative){
                if(rel<10)zero[c]+=db/4;
                else db-=zero[c];
            }
            // Keep measuring a relative run after a miss. The levels say why.
            if((!relative || rel>=10) && fabs(db-want[rel/10])>(relative?.5:.25)){
                if(!relative)return false;
                pass=false;
            }
            sum[rel/10]+=db/8;
        }
        if(rel==47){
            if(report && relative)printf("Starting balance %.2f dB left, %.2f dB right. Later steps are measured from it.\n",zero[0],zero[1]);
            if(relative)sum[0]=0;
            if(report)printf("1 kHz relative to %u Hz (dB): %.2f / %.2f / %.2f / %.2f / %.2f\n",
                pilot,sum[0],sum[1],sum[2],sum[3],sum[4]);
            return pass;
        }
    }
    return false;
}

// Run against the packaged binary with synthetic endpoints. No WASAPI device.
static bool offline(const wchar_t* engine,EditorStep edit=nullptr){
    constexpr unsigned frames=48000*5, pilot=7100;
    static struct {
        char riff[4]={'R','I','F','F'};
        DWORD size=36+frames*4;
        char fmt[8]={'W','A','V','E','f','m','t',' '};
        DWORD fmtSize=16;
        WORD type=1,channels=2;
        DWORD rate=48000,avg=192000;
        WORD step=4,bits=16;
        char data[4]={'d','a','t','a'};
        DWORD length=frames*4;
        short samples[2*frames]{};
    } wav;
    static_assert(sizeof(wav)==44+frames*4);
    auto raw=reinterpret_cast<const BYTE*>(&wav);
    wchar_t path[MAX_PATH];
    DWORD n=GetFullPathNameW(engine,MAX_PATH,path,nullptr);
    if(!n || n>=MAX_PATH || FAILED(LabOpen(path)))return false;
    for(unsigned k=0;k<frames;k+=480){
        if(k%48000==0){
            const unsigned second=k/48000;
            Setting s(cuts[second]);
            if(edit){
                if(second && FAILED(edit(second)))return false;
            }else if(FAILED(LabWrite(0,s.bytes(),s.size())))return false;
        }
        float block[960];
        for(unsigned i=0;i<480;i++)block[2*i]=block[2*i+1]=stimulus(k+i,48000,pilot);
        if(FAILED(LabBlock(0,block)))return false;
        for(unsigned i=0;i<960;i++)wav.samples[2*k+i]=short(block[i]*16000);
    }
    if(FAILED(LabClose()) || !measure(raw,sizeof(wav),pilot,true) ||
       measure(raw,sizeof(wav)-1,pilot,false) || measure(raw,sizeof(wav),pilot+100,false))return false;
    // Exercise the extended 32-bit containers used by Windows drivers,
    // including a partial leading window of silence.
    constexpr unsigned lead=1200, size=8*(frames+lead);
    static BYTE ext[68+size]={};
    memcpy(ext,raw,36);
    auto put=[](unsigned i,DWORD value){memcpy(ext+i,&value,4);};
    put(4,sizeof(ext)-8);put(16,40);put(20,0x0002fffe);put(28,384000);
    put(32,0x00200008);put(36,0x00200016);put(40,3);
    memcpy(ext+44,&FloatId,16);
    memcpy(ext+60,"data",4);put(64,size);
    for(int pass=0;pass<2;pass++){
        ext[44]=pass?1:3;
        for(unsigned i=0;i<2*frames;i++){
            BYTE* sample=ext+68+lead*8+i*4;
            if(pass){int value=wav.samples[i]*65536;memcpy(sample,&value,4);}
            else{float value=wav.samples[i]/32768.f;memcpy(sample,&value,4);}
        }
        if(!measure(ext,sizeof(ext),pilot,false))return false;
    }
    ext[44]=0;
    if(measure(ext,sizeof(ext),pilot,false))return false;
    // Reject a dry right channel even when the left has the correct sequence.
    for(unsigned i=0;i<frames;i++)wav.samples[2*i+1]=short(16000*stimulus(i,48000,pilot));
    if(measure(raw,sizeof(wav),pilot,false))return false;
    for(unsigned i=0;i<frames;i++)wav.samples[2*i+1]=wav.samples[2*i];
    // A held cut and an A/B sequence must not pass each other's checks.
    if(measure(raw,sizeof(wav),pilot,false,heldCut) || measure(raw,sizeof(wav),pilot,false,level,true) ||
       !measure(raw,sizeof(wav),pilot,false,cuts,true))return false;
    for(unsigned i=0;i<5;i++)if(i!=2)
        memcpy(wav.samples+96000*i,wav.samples+96000*2,96000*sizeof(short));
    // A cut that never changes is invisible to a relative run. It must read as
    // a missing edit there, and only the absolute check can confirm it.
    if(!measure(raw,sizeof(wav),pilot,false,heldCut) || measure(raw,sizeof(wav),pilot,false) ||
       measure(raw,sizeof(wav),pilot,false,cuts,true) || !measure(raw,sizeof(wav),pilot,false,level,true))return false;
    // Another effect may tilt the two tones by a fixed amount. The relative
    // run must see through that. The absolute run must not.
    for(unsigned i=0;i<frames;i++){
        const double t=tau*(i%48000)/48000;
        wav.samples[2*i]=wav.samples[2*i+1]=short(16000*.06*(1.6*pow(10.,cuts[i/48000]/20.)*sin(t*1000)+.7*sin(t*pilot)));
    }
    if(measure(raw,sizeof(wav),pilot,false) || !measure(raw,sizeof(wav),pilot,false,cuts,true))return false;
    // Reject a broadband volume change and a loopback sine.
    for(unsigned i=0;i<frames;i++)
        wav.samples[2*i]=wav.samples[2*i+1]=short(16000*stimulus(i,48000,pilot)*pow(10.,cuts[i/48000]/20.));
    if(measure(raw,sizeof(wav),pilot,false) || measure(raw,sizeof(wav),pilot,false,cuts,true))return false;
    for(unsigned i=0;i<frames;i++)wav.samples[2*i]=wav.samples[2*i+1]=short(1000*sin(tau*i/48));
    return !measure(raw,sizeof(wav),pilot,false);
}


// Defense in depth after Guest.ps1 matches endpoint, build and baseline.
// Require the native PnP parent too, even when launched outside the script.
static bool sysvad(const wchar_t* id){
    wchar_t instance[256],hardware[512]={};
    constexpr wchar_t prefix[]=L"{0.0.0.00000000}.";
    constexpr size_t start=sizeof(prefix)/sizeof(wchar_t)-1;
    GUID endpointId{};
    if(!id || wcslen(id)!=start+38 || wcsncmp(id,prefix,start) || id[start]!=L'{' ||
       FAILED(CLSIDFromString(id+start,&endpointId)) || swprintf(instance,256,L"SWD\\MMDEVAPI\\%ls",id)<0)return false;
    DEVINST node,parent;
    ULONG kind=0,bytes=sizeof(hardware);
    return CM_Locate_DevNodeW(&node,instance,CM_LOCATE_DEVNODE_NORMAL)==CR_SUCCESS &&
        CM_Get_Parent(&parent,node,0)==CR_SUCCESS &&
        CM_Get_DevNode_Registry_PropertyW(parent,CM_DRP_HARDWAREID,&kind,hardware,&bytes,0)==CR_SUCCESS &&
        kind==REG_MULTI_SZ && bytes<sizeof(hardware) &&
        !_wcsicmp(hardware,L"ROOT\\sysvad_ComponentizedAudioSample");
}
// The caller names one exact active output. Never a default device.
static HRESULT openOutput(const wchar_t* id,IMMDevice** out){
    *out=nullptr;
    constexpr GUID enumerator={0xbcde0395,0xe52f,0x467c,{0x8e,0x3d,0xc4,0x57,0x92,0x91,0x69,0x2e}};
    constexpr GUID enumeratorId={0xa95664d2,0x9614,0x4f35,{0xa7,0x46,0xde,0x8d,0xb6,0x36,0x17,0xe6}};
    IMMDeviceEnumerator* list=nullptr;
    auto hr=CoCreateInstance(enumerator,nullptr,CLSCTX_INPROC_SERVER,enumeratorId,(void**)&list);
    if(FAILED(hr))return hr;
    IMMDevice* device=nullptr;
    hr=list->GetDevice(id,&device);
    list->Release();
    if(FAILED(hr))return hr;
    DWORD state=0;
    hr=device->GetState(&state);
    if(FAILED(hr) || state!=DEVICE_STATE_ACTIVE){
        device->Release();return FAILED(hr)?hr:HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED);
    }
    *out=device;return S_OK;
}
static HRESULT openSpeaker(const wchar_t* id,IMMDevice** out){
    *out=nullptr;
    return sysvad(id)?openOutput(id,out):E_ACCESSDENIED;
}
// A real output qualifies only while Phase itself holds its stream slot.
// Checked again on every write, so an undo ends the connection.
static HRESULT openAttached(const wchar_t* id,IMMDevice** out){
    *out=nullptr;
    constexpr wchar_t prefix[]=L"{0.0.0.00000000}.";
    constexpr size_t start=sizeof(prefix)/sizeof(wchar_t)-1;
    GUID parsed{};
    if(!id || wcslen(id)!=start+38 || wcsncmp(id,prefix,start) || FAILED(CLSIDFromString(id+start,&parsed)))return E_ACCESSDENIED;
    wchar_t path[256],value[64]={};
    DWORD bytes=sizeof(value);
    if(swprintf(path,256,L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Render\\%ls\\FxProperties",id+start)<0 ||
       RegGetValueW(HKEY_LOCAL_MACHINE,path,L"{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},5",RRF_RT_REG_SZ,nullptr,value,&bytes) ||
       FAILED(CLSIDFromString(value,&parsed)) || parsed!=ClassId)return E_ACCESSDENIED;
    return openOutput(id,out);
}
static bool matches(IMMDevice* device,int db){
    Setting expected(db);
    return SUCCEEDED(verifyProfile(device,expected.bytes(),expected.size()));
}
// Reproduce the editor's ten-band Flat preset with only 1 kHz edited.
// A fresh process must find this exact curve without re-publishing anything.
static bool heldAfterExit(IMMDevice* device){
    HANDLE instance=OpenMutexW(SYNCHRONIZE,FALSE,L"Local\\PhaseEqualiser");
    if(instance){CloseHandle(instance);return false;}
    if(GetLastError()!=ERROR_FILE_NOT_FOUND)return false;
    struct {
        char magic[4]={'P','E','Q','1'};
        UINT32 count=10;
        double trim=0;
        struct {double hz,db,q;} bands[10]={{31.5,0,1},{63,0,1},{125,0,1},{250,0,1},{500,0,1},
                        {1000,-9,4},{2000,0,1},{4000,0,1},{8000,0,1},{16000,0,1}};
    } expected;
    static_assert(sizeof(expected)==256);
    return SUCCEEDED(verifyProfile(device,reinterpret_cast<const BYTE*>(&expected),sizeof(expected)));
}
// What Windows mixes for one real output, kept in memory as a float WAV.
// Recorded after per-app effects, before the last effects and the speaker.
struct Capture {
    IAudioClient* client=nullptr;
    IAudioCaptureClient* source=nullptr;
    BYTE* wav=nullptr;
    size_t used=44,limit=0;
    unsigned step=0;
    bool failed=false,heard=false;
    bool open(IMMDevice* device,const WAVEFORMATEX& mix){
        step=mix.nBlockAlign;
        limit=44+size_t(step)*mix.nSamplesPerSec*10;
        wav=static_cast<BYTE*>(calloc(1,limit));
        return wav && SUCCEEDED(device->Activate(IID_IAudioClient,CLSCTX_ALL,nullptr,(void**)&client)) &&
            SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_LOOPBACK,10000000,0,&mix,nullptr)) &&
            SUCCEEDED(client->GetService(IID_IAudioCaptureClient,(void**)&source)) && SUCCEEDED(client->Start());
    }
    void drain(){
        UINT32 frames=0;
        while(!failed && SUCCEEDED(source->GetNextPacketSize(&frames)) && frames){
            BYTE* data=nullptr;DWORD flags=0;
            if(FAILED(source->GetBuffer(&data,&frames,&flags,nullptr,nullptr))){failed=true;return;}
            const size_t bytes=size_t(frames)*step;
            if(bytes>limit-used)failed=true;
            else{
                if(!(flags&AUDCLNT_BUFFERFLAGS_SILENT)){
                    memcpy(wav+used,data,bytes);
                    for(size_t i=0;!heard && i<bytes/4;i++){
                        // An idle app can leave one 16-bit step (3e-5) on a silent output.
                        float s;memcpy(&s,data+i*4,4);heard=fabs(s)>1e-4;
                    }
                }
                used+=bytes;
            }
            source->ReleaseBuffer(frames);
        }
    }
    const BYTE* finish(const WAVEFORMATEX& mix){
        auto put=[&](unsigned at,DWORD value,unsigned size=4){memcpy(wav+at,&value,size);};
        memcpy(wav,"RIFF",4);put(4,DWORD(used-8));memcpy(wav+8,"WAVEfmt ",8);put(16,16);
        put(20,WAVE_FORMAT_IEEE_FLOAT,2);put(22,mix.nChannels,2);put(24,mix.nSamplesPerSec);
        put(28,mix.nSamplesPerSec*step);put(32,step,2);put(34,32,2);memcpy(wav+36,"data",4);put(40,DWORD(used-44));
        return wav;
    }
    ~Capture(){
        if(client)client->Stop();
        if(source)source->Release();
        if(client)client->Release();
        free(wav);
    }
};
static bool stream(IMMDevice* device,IAudioClient* client,IAudioRenderClient* render,
                   const WAVEFORMATEX& mix,unsigned pilot,EditorStep edit,bool held,Capture* capture=nullptr){
    const unsigned rate=mix.nSamplesPerSec;
    UINT32 capacity=0;
    if(FAILED(client->GetBufferSize(&capacity)) || !capacity || capacity>rate/5)return false;
    const auto end=GetTickCount64()+12000;
    unsigned frame=0;
    // One shared stream. Windows must deliver the updates to a running APO.
    while(frame<rate*6 && GetTickCount64()<end){
        if(capture)capture->drain();
        UINT32 padding=0;
        if(FAILED(client->GetCurrentPadding(&padding)) || padding>capacity)return false;
        if(padding==capacity){Sleep(3);continue;}
        const unsigned second=frame/rate;
        if(!held && frame%rate==0 && second>0 && second<5){
            Setting s(cuts[second]);
            if(edit){
                // Only the editor writes here. Check its result independently
                // on the original render endpoint before advancing the stream.
                if(FAILED(edit(second)) || !matches(device,cuts[second]))return false;
            }else if(!matches(device,cuts[second-1]) || FAILED(writeProfile(device,s.bytes(),s.size())))return false;
        }
        unsigned count=capacity-padding;
        if(count>rate-frame%rate)count=rate-frame%rate;
        BYTE* data=nullptr;
        if(FAILED(render->GetBuffer(count,&data)) || !data)return false;
        auto samples=reinterpret_cast<float*>(data);
        for(unsigned i=0;i<count;i++){
            float s=stimulus(frame+i,rate,pilot);
            for(unsigned c=0;c<mix.nChannels;c++)*samples++=c<2?s:0.f;
        }
        if(FAILED(render->ReleaseBuffer(count,0)))return false;
        if(!frame && FAILED(client->Start()))return false;
        frame+=count;
    }
    return frame==rate*6;
}
static bool trial(const wchar_t* id,unsigned pilot,EditorStep edit=nullptr,bool held=false){
    IMMDevice* device=nullptr;
    IAudioClient* client=nullptr;
    IAudioRenderClient* render=nullptr;
    WAVEFORMATEX* mix=nullptr;
    bool ok=false;
    if(SUCCEEDED(openSpeaker(id,&device)) && (held?heldAfterExit(device):matches(device,0)) &&
       SUCCEEDED(device->Activate(IID_IAudioClient,CLSCTX_ALL,nullptr,(void**)&client)) &&
       SUCCEEDED(client->GetMixFormat(&mix)) && mix->nSamplesPerSec>=44100 && mix->nSamplesPerSec<=192000 &&
       mix->nChannels>=2 && mix->nChannels<=8 && mix->nBlockAlign==4*mix->nChannels && mix->wBitsPerSample==32 &&
       (mix->wFormatTag==WAVE_FORMAT_IEEE_FLOAT || (mix->wFormatTag==WAVE_FORMAT_EXTENSIBLE &&
        mix->cbSize>=22 && reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix)->SubFormat==FloatId)) &&
       SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,0,1000000,0,mix,nullptr)) &&
       SUCCEEDED(client->GetService(IID_IAudioRenderClient,(void**)&render))){
        ok=stream(device,client,render,*mix,pilot,edit,held);
        client->Stop();
        if(held){
            ok=ok && heldAfterExit(device);
        }else if(!matches(device,0)){
            Setting zero(0);
            if((!matches(device,-3) && !matches(device,-9)) || FAILED(writeProfile(device,zero.bytes(),zero.size())))
                fprintf(stderr,"Failed to restore flat. Restore the guest checkpoint.\n");
            ok=false;
        }
    }
    if(render)render->Release();
    if(client)client->Release();
    CoTaskMemFree(mix);
    if(device)device->Release();
    return ok;
}
static bool floatMix(const WAVEFORMATEX* mix){
    return mix->nSamplesPerSec>=44100 && mix->nSamplesPerSec<=192000 && mix->nChannels>=2 && mix->nChannels<=8 &&
        mix->nBlockAlign==4*mix->nChannels && mix->wBitsPerSample==32 &&
        (mix->wFormatTag==WAVE_FORMAT_IEEE_FLOAT || (mix->wFormatTag==WAVE_FORMAT_EXTENSIBLE &&
         mix->cbSize>=22 && reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(mix)->SubFormat==FloatId));
}
// Six quiet seconds on one exact real output. Listening alone writes nothing.
// With edits, only an attached Phase effect has the settings store this needs.
static bool speaker(const wchar_t* id,unsigned pilot,bool edits,EditorStep edit=nullptr){
    IMMDevice* device=nullptr;
    IAudioClient* client=nullptr;
    IAudioRenderClient* render=nullptr;
    WAVEFORMATEX* mix=nullptr;
    bool ok=false;
    const char* failed="output unavailable";
    Setting zero(0);
    do{
        if(FAILED(edits?openAttached(id,&device):openOutput(id,&device))){
            if(edits)failed="Phase is not attached to this active output";
            break;
        }
        if(FAILED(device->Activate(IID_IAudioClient,CLSCTX_ALL,nullptr,(void**)&client)) ||
           FAILED(client->GetMixFormat(&mix)) || !floatMix(mix)){failed="unsupported mixer format";break;}
        Capture capture;
        if(!capture.open(device,*mix)){failed="Windows would not record this output";break;}
        // Leave other sound alone. It would also spoil the reading.
        for(int i=0;i<50;i++){Sleep(10);capture.drain();}
        if(capture.heard){failed="something else is playing on this output";break;}
        capture.used=44;
        if(edits && FAILED(writeProfile(device,zero.bytes(),zero.size()))){failed="Phase settings store unavailable";break;}
        if(FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,0,1000000,0,mix,nullptr)) ||
           FAILED(client->GetService(IID_IAudioRenderClient,(void**)&render))){failed="stream would not open";break;}
        const bool played=stream(device,client,render,*mix,pilot,edit,!edits,&capture);
        for(int i=0;i<30;i++){Sleep(10);capture.drain();}
        client->Stop();
        if(edits && !matches(device,0) && FAILED(writeProfile(device,zero.bytes(),zero.size())))
            fprintf(stderr,"Could not return the curve to flat. Undo the attachment.\n");
        if(!played){failed=edits?"playback or a curve change failed":"playback failed";break;}
        if(capture.failed || !capture.heard){failed="nothing was recorded";break;}
        ok=measure(capture.finish(*mix),capture.used,pilot,true,edits?cuts:level,true);
        failed="measured levels differ from the requested steps";
    }while(false);
    if(!ok)fprintf(stderr,"Speaker check stopped: %s.\n",failed);
    if(render)render->Release();
    if(client)client->Release();
    CoTaskMemFree(mix);
    if(device)device->Release();
    return ok;
}
#ifdef PHASE_EDITOR
// Lab-only bridge. An absent next profile is a read-only check. Reopen the
// exact active render endpoint and reject stale state before every write.
extern "C" __declspec(dllexport) HRESULT LabGuestProfile(const wchar_t* id,const BYTE* expected,
        ULONG size,BYTE* next,ULONG bytes){
    if(!expected || size<16 || size>MaxProfileBytes || (!next && bytes))return E_INVALIDARG;
    IMMDevice* device=nullptr;
    auto hr=openSpeaker(id,&device);
    if(FAILED(hr))return hr;
    hr=verifyProfile(device,expected,size);
    if(SUCCEEDED(hr) && next)hr=writeProfile(device,next,bytes);
    device->Release();return hr;
}
extern "C" __declspec(dllexport) HRESULT LabGuestRender(const wchar_t* id,unsigned pilot,EditorStep edit){
    if(!edit || pilot<6000 || pilot>9000 || pilot%10)return E_INVALIDARG;
    return trial(id,pilot,edit)?S_OK:E_FAIL;
}
extern "C" __declspec(dllexport) HRESULT LabSpeakerProfile(const wchar_t* id,const BYTE* expected,
        ULONG size,BYTE* next,ULONG bytes){
    if(!expected || size<16 || size>MaxProfileBytes || (!next && bytes))return E_INVALIDARG;
    IMMDevice* device=nullptr;
    auto hr=openAttached(id,&device);
    if(FAILED(hr))return hr;
    hr=verifyStart(device,expected,size);
    if(SUCCEEDED(hr) && next)hr=writeProfile(device,next,bytes);
    device->Release();return hr;
}
extern "C" __declspec(dllexport) HRESULT LabSpeakerRender(const wchar_t* id,unsigned pilot,EditorStep edit){
    if(!edit || pilot<6000 || pilot>9000 || pilot%10)return E_INVALIDARG;
    const bool ok=speaker(id,pilot,true,edit);
    fflush(stdout);
    return ok?S_OK:E_FAIL;
}
extern "C" __declspec(dllexport) HRESULT LabEditorOffline(const wchar_t* engine,EditorStep edit){
    if(!engine || !edit)return E_INVALIDARG;
    return offline(engine,edit)?S_OK:E_FAIL;
}
#else
static bool checkFile(const wchar_t* path,unsigned pilot,bool held=false){
    FILE* file=_wfopen(path,L"rb");
    if(!file)return false;
    bool ok=false;
    if(!fseek(file,0,SEEK_END)){
        long n=ftell(file);
        if(n>=44 && n<=128*1024*1024 && !fseek(file,0,SEEK_SET)){
            auto bytes=(BYTE*)malloc(n);
            ok=bytes && fread(bytes,1,n,file)==size_t(n) && measure(bytes,n,pilot,true,held?heldCut:cuts);
            free(bytes);
        }
    }
    fclose(file);
    return ok;
}

int wmain(int argc,wchar_t** argv){
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 1;
    bool ok=false;
    if(argc==2 && !wcscmp(argv[1],L"--offline")){
        ok=offline(L"PhaseAudio.dll");
        if(ok)puts("PASS isolated APO render and WAV meter, including negative controls");
    }else if(argc==4){
        wchar_t* tail=nullptr;
        auto pilot=wcstoul(argv[3],&tail,10);
        if(!*tail && pilot>=6000 && pilot<=9000 && !(pilot%10)){
            if(!wcscmp(argv[1],L"--sysvad"))ok=trial(argv[2],pilot);
            if(!wcscmp(argv[1],L"--listen"))ok=speaker(argv[2],pilot,false);
            if(!wcscmp(argv[1],L"--speaker"))ok=speaker(argv[2],pilot,true);
            if(!wcscmp(argv[1],L"--measure"))ok=checkFile(argv[2],pilot);
            if(!wcscmp(argv[1],L"--after-exit"))ok=trial(argv[2],pilot,nullptr,true);
            if(!wcscmp(argv[1],L"--measure-held"))ok=checkFile(argv[2],pilot,true);
        }
    }
    CoUninitialize();
    if(!ok)fprintf(stderr,"Trial failed or inconclusive.\n");
    return ok?0:1;
}
#endif
