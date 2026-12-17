#pragma once
// Synthetic media type shared only by the isolated hosts.
struct Format final:IAudioMediaType {
    UNCOMPRESSEDAUDIOFORMAT f={phase::FloatId,2,4,32,48000,3};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID,void**) override{return E_NOINTERFACE;}
    ULONG STDMETHODCALLTYPE AddRef() override{return 2;}
    ULONG STDMETHODCALLTYPE Release() override{return 1;}
    HRESULT STDMETHODCALLTYPE IsCompressedFormat(BOOL* b) override{*b=FALSE;return S_OK;}
    HRESULT STDMETHODCALLTYPE IsEqual(IAudioMediaType*,DWORD*) override{return E_NOTIMPL;}
    const WAVEFORMATEX* STDMETHODCALLTYPE GetAudioFormat() override{return nullptr;}
    HRESULT STDMETHODCALLTYPE GetUncompressedAudioFormat(UNCOMPRESSEDAUDIOFORMAT* out) override{*out=f;return S_OK;}
};
