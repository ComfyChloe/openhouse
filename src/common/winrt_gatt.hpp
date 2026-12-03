// Bluetooth LE GATT on Windows through WinRT (MinGW's ABI headers), for the installer (1.0 base station firmware)
// and openhouse-basestations (power). Windows 10 1709 or newer.
//
// Async calls are waited for by polling IAsyncInfo (no completion handlers); every thread that uses this calls
// InitThread() first (the multithreaded apartment).
#pragma once
#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <roapi.h>
// MinGW's IReference<BYTE> (GATT) and IReference<boolean> (foundation) are both IReference<unsigned char>: the GATT
// one is skipped (only get_Value is used, the same in both).
#define ____FIReference_1_BYTE_INTERFACE_DEFINED__
#include <winstring.h>
#include <windows.foundation.h>
#include <windows.devices.bluetooth.h>
#include <windows.devices.bluetooth.advertisement.h>
#include <windows.devices.bluetooth.genericattributeprofile.h>
#include <windows.devices.radios.h>
#include <windows.security.cryptography.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>

namespace lh::winrt {

// IAsyncOperation<T*> and IVectorView<T*> as any T (their methods don't depend on it)
struct IAsyncOperationRaw : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE put_Completed(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Completed(void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetResults(IInspectable**) = 0;
};
struct IVectorViewRaw : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE GetAt(UINT32, IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Size(UINT32*) = 0;
};
// IBluetoothLEDevice3 isn't in MinGW's headers: only GetGattServicesForUuidWithCacheModeAsync is used (the older
// GetGattService only knows services Windows has already cached).
MIDL_INTERFACE("aee9e493-44ac-40dc-af33-b2c13c01ca46")
IBluetoothLEDevice3Raw : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE get_DeviceAccessInformation(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE RequestAccessAsync(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGattServicesAsync(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGattServicesWithCacheModeAsync(int, IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGattServicesForUuidAsync(GUID, IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGattServicesForUuidWithCacheModeAsync(GUID, int, IAsyncOperationRaw**) = 0;
};
MIDL_INTERFACE("171dd3ee-016d-419d-838a-576cf475a3d8")
IGattDeviceServicesResultRaw : public IInspectable {
  virtual HRESULT STDMETHODCALLTYPE get_Status(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_ProtocolError(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Services(IInspectable**) = 0;
};

}  // namespace lh::winrt
__CRT_UUID_DECL(lh::winrt::IBluetoothLEDevice3Raw, 0xaee9e493, 0x44ac, 0x40dc, 0xaf, 0x33, 0xb2, 0xc1, 0x3c, 0x01, 0xca, 0x46)
__CRT_UUID_DECL(lh::winrt::IGattDeviceServicesResultRaw, 0x171dd3ee, 0x016d, 0x419d, 0x83, 0x8a, 0x57, 0x6c, 0xf4, 0x75, 0xa3, 0xd8)

namespace lh::winrt {

namespace wf = ABI::Windows::Foundation;
namespace wfc = ABI::Windows::Foundation::Collections;
namespace bt = ABI::Windows::Devices::Bluetooth;
namespace adv = ABI::Windows::Devices::Bluetooth::Advertisement;
namespace gatt = ABI::Windows::Devices::Bluetooth::GenericAttributeProfile;
using ABI::Windows::Storage::Streams::IBuffer;

template <class T>
struct Ptr {
  T* p = nullptr;
  Ptr() = default;
  Ptr(const Ptr&) = delete;
  Ptr& operator=(const Ptr&) = delete;
  ~Ptr() { Reset(); }
  void Reset() {
    if (p) p->Release();
    p = nullptr;
  }
  T** Put() {
    Reset();
    return &p;
  }
  T* operator->() const { return p; }
  explicit operator bool() const { return p != nullptr; }
  template <class U>
  bool As(Ptr<U>* out) const {
    return p && SUCCEEDED(p->QueryInterface(__uuidof(U), reinterpret_cast<void**>(out->Put())));
  }
};

struct HStr {
  HSTRING h = nullptr;
  explicit HStr(const wchar_t* s) { WindowsCreateString(s, UINT32(wcslen(s)), &h); }
  ~HStr() { if (h) WindowsDeleteString(h); }
};

inline void InitThread() { RoInitialize(RO_INIT_MULTITHREADED); }   // already done on this thread: fine

template <class I>
bool Factory(const wchar_t* cls, Ptr<I>* out) {
  HStr name(cls);
  return SUCCEEDED(RoGetActivationFactory(name.h, __uuidof(I), reinterpret_cast<void**>(out->Put())));
}

// Waits for an IAsyncOperation and takes its result (releases op).
template <class Op, class R>
bool Await(Op* op, R** result, int timeoutMs = 30000) {
  if (!op) return false;
  Ptr<::IAsyncInfo> info;
  if (FAILED(op->QueryInterface(__uuidof(::IAsyncInfo), reinterpret_cast<void**>(info.Put())))) { op->Release(); return false; }
  AsyncStatus status = AsyncStatus::Started;
  for (int waited = 0; waited < timeoutMs; waited += 5) {
    if (FAILED(info->get_Status(&status)) || status != AsyncStatus::Started) break;
    Sleep(5);
  }
  bool ok = false;
  if (status == AsyncStatus::Completed) ok = SUCCEEDED(op->GetResults(result));
  else info->Cancel();
  op->Release();
  return ok;
}

inline bool ParseGuid(const char* s, GUID* g) {
  unsigned a, b, c, d[8];
  if (std::sscanf(s, "%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x", &a, &b, &c, &d[0], &d[1], &d[2], &d[3], &d[4], &d[5],
                  &d[6], &d[7]) != 11)
    return false;
  g->Data1 = a;
  g->Data2 = USHORT(b);
  g->Data3 = USHORT(c);
  for (int i = 0; i < 8; ++i) g->Data4[i] = BYTE(d[i]);
  return true;
}

inline bool ToBuffer(const std::string& data, IBuffer** out) {
  Ptr<ABI::Windows::Security::Cryptography::ICryptographicBufferStatics> cb;
  if (!Factory(L"Windows.Security.Cryptography.CryptographicBuffer", &cb)) return false;
  return SUCCEEDED(cb->CreateFromByteArray(UINT32(data.size()), reinterpret_cast<BYTE*>(const_cast<char*>(data.data())), out));
}

inline bool FromBuffer(IBuffer* buffer, std::string* out) {
  Ptr<ABI::Windows::Security::Cryptography::ICryptographicBufferStatics> cb;
  if (!buffer || !Factory(L"Windows.Security.Cryptography.CryptographicBuffer", &cb)) return false;
  UINT32 n = 0;
  BYTE* bytes = nullptr;
  if (FAILED(cb->CopyToByteArray(buffer, &n, &bytes))) return false;
  out->assign(reinterpret_cast<char*>(bytes), n);
  CoTaskMemFree(bytes);
  return true;
}

// ---- adapter ----

// A Bluetooth adapter that does Bluetooth LE, with its radio on.
inline bool AdapterOn() {
  InitThread();
  Ptr<bt::IBluetoothAdapterStatics> statics;
  if (!Factory(L"Windows.Devices.Bluetooth.BluetoothAdapter", &statics)) return false;
  wf::IAsyncOperation<bt::BluetoothAdapter*>* op = nullptr;
  statics->GetDefaultAsync(&op);
  Ptr<bt::IBluetoothAdapter> adapter;
  boolean le = false;
  if (!Await(op, adapter.Put(), 5000) || !adapter || FAILED(adapter->get_IsLowEnergySupported(&le)) || !le) return false;
  namespace radios = ABI::Windows::Devices::Radios;
  wf::IAsyncOperation<radios::Radio*>* rop = nullptr;
  adapter->GetRadioAsync(&rop);
  Ptr<radios::IRadio> radio;
  radios::RadioState state = radios::RadioState_Unknown;
  // MinGW declares get_State with one * too many; it writes the enum all the same
  if (Await(rop, radio.Put(), 5000) && radio && SUCCEEDED(radio->get_State(reinterpret_cast<decltype(&state)*>(&state))))
    return state == radios::RadioState_On;
  return true;   // no radio to ask: assume it's on
}

// ---- advertisements ----

struct Heard {
  std::string name;
  int rssi = 0;
  std::chrono::steady_clock::time_point at;
};

class Scanner {
 public:
  static Scanner& Get() {
    static Scanner s;
    return s;
  }
  // Starts listening (active scanning: names come in scan responses). Also what makes Windows able to find a device
  // by its address again.
  void Start() {
    InitThread();
    std::lock_guard l(m_);
    if (watcher_) return;
    Ptr<IInspectable> instance;
    HStr cls(L"Windows.Devices.Bluetooth.Advertisement.BluetoothLEAdvertisementWatcher");
    if (FAILED(RoActivateInstance(cls.h, instance.Put())) || !instance.As(&watcher_)) {
      watcher_.Reset();
      return;
    }
    watcher_->put_ScanningMode(adv::BluetoothLEScanningMode_Active);
    auto* handler = new Received(this);
    watcher_->add_Received(handler, &token_);
    handler->Release();
    watcher_->Start();
  }
  void Stop() {
    std::lock_guard l(m_);
    if (!watcher_) return;
    watcher_->Stop();
    watcher_->remove_Received(token_);
    watcher_.Reset();
  }
  bool Running() {
    std::lock_guard l(m_);
    return bool(watcher_);
  }
  // address -> what was heard
  std::map<uint64_t, Heard> Snapshot() {
    std::lock_guard l(heardM_);
    return heard_;
  }

 private:
  using Handler = wf::ITypedEventHandler<adv::BluetoothLEAdvertisementWatcher*, adv::BluetoothLEAdvertisementReceivedEventArgs*>;
  class Received : public Handler {
   public:
    explicit Received(Scanner* s) : s_(s) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
      if (iid == __uuidof(IUnknown) || iid == __uuidof(IAgileObject) || iid == __uuidof(Handler)) {
        *out = this;
        AddRef();
        return S_OK;
      }
      *out = nullptr;
      return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
      const ULONG n = --refs_;
      if (!n) delete this;
      return n;
    }
    HRESULT STDMETHODCALLTYPE Invoke(adv::IBluetoothLEAdvertisementWatcher*, adv::IBluetoothLEAdvertisementReceivedEventArgs* args) override {
      UINT64 address = 0;
      INT16 rssi = 0;
      args->get_BluetoothAddress(&address);
      args->get_RawSignalStrengthInDBm(&rssi);
      std::string name;
      Ptr<adv::IBluetoothLEAdvertisement> ad;
      HSTRING h = nullptr;
      if (SUCCEEDED(args->get_Advertisement(ad.Put())) && ad && SUCCEEDED(ad->get_LocalName(&h)) && h) {
        UINT32 n = 0;
        const wchar_t* w = WindowsGetStringRawBuffer(h, &n);
        for (UINT32 i = 0; i < n; ++i) name += w[i] < 128 ? char(w[i]) : '?';
        WindowsDeleteString(h);
      }
      std::lock_guard l(s_->heardM_);
      Heard& heard = s_->heard_[address];
      if (!name.empty()) heard.name = name;   // the name comes in the scan response, not in every advertisement
      heard.rssi = rssi;
      heard.at = std::chrono::steady_clock::now();
      return S_OK;
    }

   private:
    Scanner* s_;
    std::atomic<ULONG> refs_{1};
  };

  std::mutex m_, heardM_;
  Ptr<adv::IBluetoothLEAdvertisementWatcher> watcher_;
  EventRegistrationToken token_{};
  std::map<uint64_t, Heard> heard_;
};

// ---- a device ----

constexpr int kCached = 0, kUncached = 1;   // BluetoothCacheMode

class Device {
 public:
  ~Device() { Close(); }

  // The device at address (Windows may not know it until it's heard: see Scanner).
  bool Open(uint64_t address, std::string* error) {
    InitThread();
    Close();
    Ptr<bt::IBluetoothLEDeviceStatics> statics;
    if (!Factory(L"Windows.Devices.Bluetooth.BluetoothLEDevice", &statics)) { *error = "Bluetooth LE isn't available"; return false; }
    wf::IAsyncOperation<bt::BluetoothLEDevice*>* op = nullptr;
    statics->FromBluetoothAddressAsync(address, &op);
    if (!Await(op, device_.Put()) || !device_) { *error = "Lighthouse not found"; return false; }
    return true;
  }

  bool Read(const char* service, const char* chr, int cache, std::string* out, std::string* error) {
    gatt::IGattCharacteristic* c = Characteristic(service, chr, cache, error);
    if (!c) return false;
    wf::IAsyncOperation<gatt::GattReadResult*>* op = nullptr;
    c->ReadValueWithCacheModeAsync(bt::BluetoothCacheMode_Uncached, &op);
    Ptr<gatt::IGattReadResult> result;
    gatt::GattCommunicationStatus status = gatt::GattCommunicationStatus_Unreachable;
    if (!Await(op, result.Put()) || !result || FAILED(result->get_Status(&status)) || status != gatt::GattCommunicationStatus_Success) {
      *error = "read failed";
      return false;
    }
    Ptr<IBuffer> value;
    result->get_Value(value.Put());
    if (!FromBuffer(value.p, out)) { *error = "read failed"; return false; }
    return true;
  }

  // 0: written; an ATT error code; -1: failed some other way (error says how). withResponse: the device confirms it.
  int Write(const char* service, const char* chr, int cache, const std::string& data, bool withResponse, std::string* error) {
    gatt::IGattCharacteristic* c = Characteristic(service, chr, cache, error);
    if (!c) return -1;
    Ptr<gatt::IGattCharacteristic3> c3;
    Ptr<IBuffer> buffer;
    if (!ToBuffer(data, buffer.Put())) { *error = "out of memory"; return -1; }
    if (FAILED(c->QueryInterface(__uuidof(gatt::IGattCharacteristic3), reinterpret_cast<void**>(c3.Put())))) {
      // before Windows 10 1709: no ATT error code, only success or not
      wf::IAsyncOperation<gatt::GattCommunicationStatus>* op = nullptr;
      c->WriteValueWithOptionAsync(buffer.p, withResponse ? gatt::GattWriteOption_WriteWithResponse : gatt::GattWriteOption_WriteWithoutResponse, &op);
      gatt::GattCommunicationStatus status = gatt::GattCommunicationStatus_Unreachable;
      if (!AwaitValue(op, &status)) { *error = "write failed"; return -1; }
      if (status == gatt::GattCommunicationStatus_Success) return 0;
      *error = "write failed";
      return -1;
    }
    wf::IAsyncOperation<gatt::GattWriteResult*>* op = nullptr;
    c3->WriteValueWithResultAndOptionAsync(buffer.p, withResponse ? gatt::GattWriteOption_WriteWithResponse : gatt::GattWriteOption_WriteWithoutResponse, &op);
    Ptr<gatt::IGattWriteResult> result;
    gatt::GattCommunicationStatus status = gatt::GattCommunicationStatus_Unreachable;
    if (!Await(op, result.Put()) || !result || FAILED(result->get_Status(&status))) {
      *error = "lost the connection";
      return -1;
    }
    if (status == gatt::GattCommunicationStatus_Success) return 0;
    if (status == gatt::GattCommunicationStatus_ProtocolError) {
      Ptr<wf::IReference<BYTE>> code;
      BYTE att = 0;
      if (SUCCEEDED(result->get_ProtocolError(code.Put())) && code && SUCCEEDED(code->get_Value(&att))) return att;
    }
    *error = status == gatt::GattCommunicationStatus_AccessDenied ? "access denied" : "unreachable";
    return -1;
  }

  // Drops the connection (Windows keeps one while anything holds the device or its services).
  void Close() {
    chars_.clear();
    for (auto& [uuid, s] : services_) CloseObject(s.p);
    services_.clear();
    CloseObject(device_.p);
    device_.Reset();
  }

 private:
  template <class Op, class V>
  static bool AwaitValue(Op* op, V* value, int timeoutMs = 30000) {
    if (!op) return false;
    Ptr<::IAsyncInfo> info;
    if (FAILED(op->QueryInterface(__uuidof(::IAsyncInfo), reinterpret_cast<void**>(info.Put())))) { op->Release(); return false; }
    AsyncStatus status = AsyncStatus::Started;
    for (int waited = 0; waited < timeoutMs; waited += 5) {
      if (FAILED(info->get_Status(&status)) || status != AsyncStatus::Started) break;
      Sleep(5);
    }
    const bool ok = status == AsyncStatus::Completed && SUCCEEDED(op->GetResults(value));
    if (status == AsyncStatus::Started) info->Cancel();
    op->Release();
    return ok;
  }

  template <class T>
  static void CloseObject(T* object) {
    Ptr<wf::IClosable> closable;
    if (object && SUCCEEDED(object->QueryInterface(__uuidof(wf::IClosable), reinterpret_cast<void**>(closable.Put())))) closable->Close();
  }

  gatt::IGattDeviceService* Service(const char* uuid, int cache, std::string* error) {
    auto have = services_.find(uuid);
    if (have != services_.end()) return have->second.p;
    if (!device_) { *error = "not open"; return nullptr; }
    GUID g;
    ParseGuid(uuid, &g);
    Ptr<gatt::IGattDeviceService>& s = services_[uuid];
    Ptr<IBluetoothLEDevice3Raw> d3;
    if (device_.As(&d3)) {
      IAsyncOperationRaw* op = nullptr;
      d3->GetGattServicesForUuidWithCacheModeAsync(g, cache, &op);
      Ptr<IGattDeviceServicesResultRaw> result;
      IInspectable* r = nullptr;
      if (Await(op, &r) && r) {
        r->QueryInterface(__uuidof(IGattDeviceServicesResultRaw), reinterpret_cast<void**>(result.Put()));
        r->Release();
      }
      int status = -1;
      IInspectable* list = nullptr;
      if (result && SUCCEEDED(result->get_Status(&status)) && status == 0 && SUCCEEDED(result->get_Services(&list)) && list) {
        auto* view = reinterpret_cast<IVectorViewRaw*>(list);
        UINT32 n = 0;
        IInspectable* first = nullptr;
        if (SUCCEEDED(view->get_Size(&n)) && n && SUCCEEDED(view->GetAt(0, &first)) && first) {
          first->QueryInterface(__uuidof(gatt::IGattDeviceService), reinterpret_cast<void**>(s.Put()));
          first->Release();
        }
        list->Release();
      }
    }
    if (!s) device_->GetGattService(g, s.Put());   // older Windows: from what's cached
    if (!s) {
      services_.erase(uuid);
      *error = "service not found";
      return nullptr;
    }
    return s.p;
  }

  gatt::IGattCharacteristic* Characteristic(const char* service, const char* chr, int cache, std::string* error) {
    auto have = chars_.find(chr);
    if (have != chars_.end()) return have->second.p;
    gatt::IGattDeviceService* s = Service(service, cache, error);
    if (!s) return nullptr;
    GUID g;
    ParseGuid(chr, &g);
    Ptr<gatt::IGattDeviceService3> s3;
    Ptr<gatt::IGattCharacteristic>& c = chars_[chr];
    if (SUCCEEDED(s->QueryInterface(__uuidof(gatt::IGattDeviceService3), reinterpret_cast<void**>(s3.Put())))) {
      wf::IAsyncOperation<gatt::GattCharacteristicsResult*>* op = nullptr;
      s3->GetCharacteristicsForUuidWithCacheModeAsync(g, cache ? bt::BluetoothCacheMode_Uncached : bt::BluetoothCacheMode_Cached, &op);
      Ptr<gatt::IGattCharacteristicsResult> result;
      gatt::GattCommunicationStatus status = gatt::GattCommunicationStatus_Unreachable;
      Ptr<wfc::IVectorView<gatt::GattCharacteristic*>> list;
      UINT32 n = 0;
      if (Await(op, result.Put()) && result && SUCCEEDED(result->get_Status(&status)) && status == gatt::GattCommunicationStatus_Success &&
          SUCCEEDED(result->get_Characteristics(list.Put())) && list && SUCCEEDED(list->get_Size(&n)) && n)
        list->GetAt(0, c.Put());
    }
    if (!c) {
      chars_.erase(chr);
      *error = "characteristic not found";
      return nullptr;
    }
    return c.p;
  }

  Ptr<bt::IBluetoothLEDevice> device_;
  std::map<std::string, Ptr<gatt::IGattDeviceService>> services_;
  std::map<std::string, Ptr<gatt::IGattCharacteristic>> chars_;
};

// A device by address the way OVR Lighthouse Manager finds one: when Windows doesn't know it, listen for
// advertisements for a moment and ask again (up to 10 times).
inline bool OpenHeard(Device& d, uint64_t address, std::string* error) {
  for (int attempt = 0; attempt < 10; ++attempt) {
    if (d.Open(address, error)) return true;
    Scanner::Get().Start();
    Sleep(500);
  }
  return false;
}

}  // namespace lh::winrt

#endif  // _WIN32
