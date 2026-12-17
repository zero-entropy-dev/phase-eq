#pragma once
#define __REQUIRED_RPCNDR_H_VERSION__ 475
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <propsys.h>
#include <audioengineextensionapo.h>
#include "engine.h"

namespace phase {
constexpr GUID ClassId={0xd1407ea2,0x6804,0x4a65,{0x99,0xa5,0x47,0xed,0x1b,0x24,0x88,0xbc}};
constexpr GUID BaseId={0xfd7f2b29,0x24d0,0x4b5c,{0xb1,0x77,0x59,0x2c,0x39,0xf9,0xca,0x10}};
constexpr GUID RtId={0x9e1d6a6d,0xddbc,0x4e95,{0xa4,0xc7,0xad,0x64,0xba,0x37,0x84,0x6c}};
constexpr GUID ConfigId={0x0e5ed805,0xaba6,0x49c3,{0x8f,0x9a,0x2b,0x8c,0x88,0x9c,0x4f,0xa8}};
constexpr GUID CurveId={0x486fba90,0x17c3,0x4aed,{0xa3,0xa0,0x4e,0xc0,0xa5,0x28,0xee,0x36}};
constexpr GUID FloatId={3,0,0x10,{0x80,0,0,0xaa,0,0x38,0x9b,0x71}};
// MinGW's MIDL_INTERFACE omits uuid attributes. Values from audioenginebaseapo.h and ksmedia.h.
constexpr GUID EffectsId={0x5fa00f27,0xadd6,0x499a,{0x8a,0x9d,0x6b,0x98,0x52,0x1f,0xa7,0x5b}};
constexpr GUID Effects2Id={0xbafe99d2,0x7436,0x44ce,{0x9e,0x0e,0x4d,0x89,0xaf,0xbf,0xff,0x56}};
constexpr GUID Effects3Id={0xc58b31cd,0xfc6a,0x4255,{0xbc,0x1f,0xad,0x29,0xbb,0x0a,0x4a,0x17}};
constexpr GUID NotificationsId={0x56b0c76f,0x02fd,0x4b21,{0xa5,0x2e,0x9f,0x82,0x19,0xfc,0x86,0xe4}};
constexpr GUID FxStoreId={0x302ae7f9,0xd7e0,0x43e4,{0x97,0x1b,0x1f,0x82,0x93,0x61,0x3d,0x2a}};
constexpr GUID EqualizerId={0x6f64adc3,0x8211,0x11e2,{0x8c,0x70,0x2c,0x27,0xd7,0xf0,0x01,0xfa}};
constexpr GUID RawMode={0x9e90ea20,0xb493,0x4fd1,{0xa1,0xa8,0x7e,0x13,0x61,0xa9,0x56,0xcf}};
constexpr PROPERTYKEY ProfileKey={ClassId,2};
// Both ends use the same per-output context. Never fall back to another device.
inline HRESULT userStore(IMMDevice* endpoint,DWORD access,IPropertyStore** result){
    *result=nullptr;
    GUID context=ClassId;
    PROPVARIANT params{};params.vt=VT_CLSID;params.puuid=&context;
    IAudioSystemEffectsPropertyStore* stores=nullptr;
    auto hr=endpoint->Activate(FxStoreId,CLSCTX_INPROC_SERVER,&params,(void**)&stores);
    if(FAILED(hr))return hr;
    hr=stores->OpenUserPropertyStore(access,result);
    stores->Release();
    return hr;
}
// Reopen on the same endpoint. A writer can still see its own cached value.
// This confirms persistence only. The audio test checks actual processing.
inline HRESULT verifyProfile(IMMDevice* endpoint,const BYTE* data,ULONG bytes){
    IPropertyStore* store=nullptr;
    auto hr=userStore(endpoint,STGM_READ,&store);
    if(FAILED(hr))return hr;
    PROPVARIANT value{};
    hr=store->GetValue(ProfileKey,&value);
    if(SUCCEEDED(hr) && (value.vt!=VT_BLOB || value.blob.cbSize!=bytes ||
        !value.blob.pBlobData || memcmp(value.blob.pBlobData,data,bytes)))
        hr=HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    PropVariantClear(&value);
    store->Release();
    return hr;
}
// A new attachment has a settings store without a curve. That plays flat.
// A missing store or any other curve still fails.
inline HRESULT verifyStart(IMMDevice* endpoint,const BYTE* data,ULONG bytes){
    constexpr BYTE flat[16]={'P','E','Q','1'};
    const auto exact=verifyProfile(endpoint,data,bytes);
    if(SUCCEEDED(exact) || bytes!=sizeof(flat) || memcmp(data,flat,bytes))return exact;
    IPropertyStore* store=nullptr;
    auto hr=userStore(endpoint,STGM_READ,&store);
    if(FAILED(hr))return hr;
    PROPVARIANT value{};
    hr=store->GetValue(ProfileKey,&value);
    if(SUCCEEDED(hr) && value.vt!=VT_EMPTY)hr=exact;
    PropVariantClear(&value);
    store->Release();
    return hr;
}
// Lab control thread only. Never retry on another output.
inline HRESULT writeProfile(IMMDevice* endpoint,BYTE* data,ULONG bytes){
    if(!endpoint || !data || bytes<16 || bytes>MaxProfileBytes)return E_INVALIDARG;
    IPropertyStore* store=nullptr;
    auto hr=userStore(endpoint,STGM_READWRITE,&store);
    if(FAILED(hr))return hr;
    PROPVARIANT value{};value.vt=VT_BLOB;value.blob={bytes,data};
    hr=store->SetValue(ProfileKey,value);
    if(SUCCEEDED(hr))hr=store->Commit();
    store->Release();
    return FAILED(hr)?hr:verifyProfile(endpoint,data,bytes);
}
// In-process control for the isolated host. No IPC or Windows registration.
struct ICurve: IUnknown {
    virtual HRESULT STDMETHODCALLTYPE SetCurve(const Profile* p)=0;
};
}
