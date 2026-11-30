#pragma once
#include <QString>
#include <optional>
#include <cmath>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#endif

// Used only inside the isolated volume helper. One exact endpoint and one COM
// apartment per helper lifetime. Never fall back to a default endpoint or DSP.
namespace EndpointVolume {
struct Snapshot { float level=0; std::optional<bool> hardwareMute; };
inline bool valid(float v) noexcept {return std::isfinite(v) && v>=0 && v<=1;}
#ifdef Q_OS_WIN
class Session {
    HRESULT apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    IMMDeviceEnumerator *enumerator=nullptr;
    IMMDevice *device=nullptr;
    IAudioEndpointVolume *volume=nullptr;
    std::optional<DWORD> flags() const {
        DWORD state=0, supported=0;
        if(!device || !volume || FAILED(device->GetState(&state)) || state!=DEVICE_STATE_ACTIVE ||
           FAILED(volume->QueryHardwareSupport(&supported)) || !(supported&ENDPOINT_HARDWARE_SUPPORT_VOLUME))return {};
        return supported;
    }
public:
    Session()=default;
    Session(const Session&)=delete; Session& operator=(const Session&)=delete;
    ~Session(){if(volume)volume->Release();if(device)device->Release();if(enumerator)enumerator->Release();if(SUCCEEDED(apartment))CoUninitialize();}
    bool open(const QString &id){
        if(id.isEmpty() || (FAILED(apartment) && apartment!=RPC_E_CHANGED_MODE) || enumerator)return false;
        constexpr GUID clsid{0xbcde0395,0xe52f,0x467c,{0x8e,0x3d,0xc4,0x57,0x92,0x91,0x69,0x2e}};
        constexpr GUID enumeratorIid{0xa95664d2,0x9614,0x4f35,{0xa7,0x46,0xde,0x8d,0xb6,0x36,0x17,0xe6}};
        constexpr GUID volumeIid{0x5cdf2c82,0x841e,0x4546,{0x97,0x22,0x0c,0xf7,0x40,0x78,0x22,0x9a}};
        if(FAILED(CoCreateInstance(clsid,nullptr,CLSCTX_INPROC_SERVER,enumeratorIid,reinterpret_cast<void**>(&enumerator)))||!enumerator)return false;
        if(FAILED(enumerator->GetDevice(reinterpret_cast<LPCWSTR>(id.utf16()),&device))||!device)return false;
        if(FAILED(device->Activate(volumeIid,CLSCTX_ALL,nullptr,reinterpret_cast<void**>(&volume)))||!volume)return false;
        return flags().has_value();
    }
    std::optional<Snapshot> access(std::optional<float> requested={},bool restore=false){
        const auto supported=flags();
        if(!supported || (requested && !valid(*requested)))return {};
        float observed=0;
        if(FAILED(volume->GetMasterVolumeLevelScalar(&observed)) || !valid(observed))return {};
        // Restore only downwards. Explicit user operations can change either way.
        if(requested && (!restore || *requested<observed)){
            if(FAILED(volume->SetMasterVolumeLevelScalar(*requested,nullptr)) ||
               FAILED(volume->GetMasterVolumeLevelScalar(&observed)) || !valid(observed))return {};
        }
        Snapshot result{observed,{}};
        if(*supported&ENDPOINT_HARDWARE_SUPPORT_MUTE){BOOL mute=FALSE;if(SUCCEEDED(volume->GetMute(&mute)))result.hardwareMute=bool(mute);}
        return result;
    }
};
#endif
}
