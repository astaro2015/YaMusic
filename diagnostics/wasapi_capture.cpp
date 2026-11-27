// Standalone Windows shared-mode render endpoint loopback recorder.
// No microphone, network or account access. Records the selected system mix.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

template<class T> struct Com { T *p{}; ~Com(){if(p)p->Release();} T **out(){return &p;} T *operator->() const{return p;} Com()=default; Com(const Com&)=delete; };
struct Apartment { Apartment(){auto r=CoInitializeEx(nullptr,COINIT_MULTITHREADED);if(FAILED(r))throw std::runtime_error("CoInitializeEx");} ~Apartment(){CoUninitialize();} };
struct Format { WAVEFORMATEX *p{}; ~Format(){CoTaskMemFree(p);} };
static void check(HRESULT hr,const char *label) { if(FAILED(hr)) { char buf[64]; std::snprintf(buf,sizeof buf," HRESULT=0x%08lx",(unsigned long)hr); throw std::runtime_error(std::string(label)+buf); } }
// Explicit IDs avoid dependence on compiler-specific __uuidof support.
static const GUID clsidEnumerator={0xbcde0395,0xe52f,0x467c,{0x8e,0x3d,0xc4,0x57,0x92,0x91,0x69,0x2e}};
static const GUID iidEnumerator={0xa95664d2,0x9614,0x4f35,{0xa7,0x46,0xde,0x8d,0xb6,0x36,0x17,0xe6}};
static const GUID iidAudioClient={0x1cb9ad4c,0xdbfa,0x4c32,{0xb1,0x78,0xc2,0xf5,0x68,0xa7,0x03,0xb2}};
static const GUID iidCapture={0xc8adbd64,0xe71e,0x48a0,{0xa4,0xde,0x18,0x5c,0x39,0x5c,0xd3,0x17}};
struct File { FILE *p{}; explicit File(const wchar_t *path){p=_wfopen(path,L"wbx");if(!p)throw std::runtime_error("Cannot create output (file must not exist)");} ~File(){if(p)std::fclose(p);} void write(const void *d,size_t n){if(std::fwrite(d,1,n,p)!=n)throw std::runtime_error("Write failed");} void u32(uint32_t n){unsigned char b[4]={(unsigned char)n,(unsigned char)(n>>8),(unsigned char)(n>>16),(unsigned char)(n>>24)};write(b,4);} };
int wmain(int argc,wchar_t **argv) {
 if(argc!=3){std::cerr<<"Usage: YaMusicLoopback.exe NEW_FILE.wav seconds (1-120)\n";return 2;}
 wchar_t *end=nullptr; long seconds=std::wcstol(argv[2],&end,10);if(!end||*end||seconds<1||seconds>120)return 2;
 bool created=false;
 try {
  Apartment apartment; Com<IMMDeviceEnumerator> enumerator; Com<IMMDevice> device; Com<IAudioClient> client; Com<IAudioCaptureClient> capture; Format format;
  check(CoCreateInstance(clsidEnumerator,nullptr,CLSCTX_ALL,iidEnumerator,reinterpret_cast<void**>(enumerator.out())),"Enumerator");
  check(enumerator->GetDefaultAudioEndpoint(eRender,eMultimedia,device.out()),"Default multimedia output");
  check(device->Activate(iidAudioClient,CLSCTX_ALL,nullptr,reinterpret_cast<void**>(client.out())),"AudioClient");
  check(client->GetMixFormat(&format.p),"Mix format");
  auto *f=format.p;
  if(!f||!f->nSamplesPerSec||!f->nBlockAlign||!f->nChannels||f->cbSize>128)throw std::runtime_error("Invalid mix format");
  const uint64_t frames=uint64_t(f->nSamplesPerSec)*seconds, bytes=frames*f->nBlockAlign;
  if(bytes>0x7fff0000)throw std::runtime_error("Capture too large");
  check(client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_LOOPBACK,10000000,0,f,nullptr),"Loopback Initialize");
  check(client->GetService(iidCapture,reinterpret_cast<void**>(capture.out())),"Capture service");
  File file(argv[1]); created=true;
  const uint32_t fmtSize=18u+f->cbSize, dataSize=static_cast<uint32_t>(bytes);
  file.write("RIFF",4);file.u32(4+8+fmtSize+(fmtSize&1)+8+dataSize+(dataSize&1));file.write("WAVEfmt ",8);file.u32(fmtSize);file.write(f,fmtSize);unsigned char zero=0;if(fmtSize&1)file.write(&zero,1);file.write("data",4);file.u32(dataSize);
  check(client->Start(),"Capture Start");
  uint64_t total=0; bool discontinuity=false; const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(seconds+10);
  std::cout<<"Recording system output, "<<seconds<<" s; keep target audio playing.\n";
  while(total<frames) {
   if(std::chrono::steady_clock::now()>deadline)throw std::runtime_error("Capture timeout (no active endpoint audio?)");
   UINT32 packet=0;check(capture->GetNextPacketSize(&packet),"GetNextPacketSize");
   if(!packet){Sleep(5);continue;}
   BYTE *data=nullptr;UINT32 count=0;DWORD flags=0;
   check(capture->GetBuffer(&data,&count,&flags,nullptr,nullptr),"GetBuffer");
   if(total && (flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY))discontinuity=true;
   const auto take=std::min<uint64_t>(count,frames-total); const auto n=static_cast<size_t>(take*f->nBlockAlign);
   try {if(flags&AUDCLNT_BUFFERFLAGS_SILENT){std::vector<unsigned char> silent(n,0);file.write(silent.data(),n);} else if(data)file.write(data,n);else throw std::runtime_error("Null packet");}
   catch(...){capture->ReleaseBuffer(count);throw;}
   check(capture->ReleaseBuffer(count),"ReleaseBuffer");total+=take;
  }
  check(client->Stop(),"Capture Stop");if(dataSize&1)file.write(&zero,1);
  if(std::fflush(file.p)!=0)throw std::runtime_error("Flush failed");
  if(discontinuity)throw std::runtime_error("Audio discontinuity; repeat measurement");
  std::cout<<"PASS: "<<total<<" frames, "<<f->nSamplesPerSec<<" Hz, "<<f->nChannels<<" channels, mix format bits="<<f->wBitsPerSample<<"\n";
  return 0;
 } catch(const std::exception &e) { if(created)DeleteFileW(argv[1]);std::cerr<<"ERROR: "<<e.what()<<"\n";return 1; }
}
