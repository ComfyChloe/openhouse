// Bluetooth LE GATT on Windows through WinRT, for the installer (1.0 base station firmware over Bluetooth).
// Windows 10 1709 or newer.
//
// The WinRT interfaces used here are declared below (their IIDs and methods in vtable order, up to the last one used)
// instead of coming from MinGW's windows.devices.*.h: older MinGW (Ubuntu's, which CI builds with) doesn't have them.
// tests/winrt_abi_check.cpp compares every declaration with MinGW's own headers where they exist.
//
// Async calls are waited for by polling IAsyncInfo (no completion handlers); every thread that uses this calls
// InitThread() first (the multithreaded apartment).
#pragma once
#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <inspectable.h>
#include <objbase.h>
#include <roapi.h>
#include <winstring.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <map>
#include <mutex>
#include <string>

namespace lh::winrt {

// ---- the interfaces (IInspectable's three methods come first in each) ----
namespace abi {

// The values of the WinRT enums used
enum AsyncStatus : int { Started = 0, Completed = 1, Canceled = 2, Error = 3 };
enum GattCommunicationStatus : int { GattSuccess = 0, GattUnreachable = 1, GattProtocolError = 2, GattAccessDenied = 3 };
enum GattWriteOption : int { WriteWithResponse = 0, WriteWithoutResponse = 1 };
enum BluetoothCacheMode : int { Cached = 0, Uncached = 1 };
enum BluetoothLEScanningMode : int { Passive = 0, Active = 1 };
enum RadioState : int { RadioUnknown = 0, RadioOn = 1, RadioOff = 2, RadioDisabled = 3 };
struct EventToken { INT64 value; };

#define LH_IID(a, b, c, d0, d1, d2, d3, d4, d5, d6, d7) \
  static constexpr GUID iid{a, b, c, {d0, d1, d2, d3, d4, d5, d6, d7}};

// Windows.Foundation
struct IAsyncInfo : IInspectable {
  LH_IID(0x00000036, 0x0000, 0x0000, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46)
  virtual HRESULT STDMETHODCALLTYPE get_Id(UINT32*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Status(AsyncStatus*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_ErrorCode(HRESULT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE Cancel() = 0;
};
// IAsyncOperation<T> for any T: put_Completed, get_Completed, GetResults (T's result written through the pointer)
struct IAsyncOperation : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE put_Completed(void*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Completed(void**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetResults(void*) = 0;
};
// IVectorView<T*> for any T
struct IVectorView : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE GetAt(UINT32, IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Size(UINT32*) = 0;
};
// IReference<BYTE> (and any IReference<8-bit>)
struct IReferenceByte : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE get_Value(BYTE*) = 0;
};
struct IClosable : IInspectable {
  LH_IID(0x30d5a829, 0x7fa4, 0x4026, 0x83, 0xbb, 0xd7, 0x5b, 0xae, 0x4e, 0xa9, 0x9e)
  virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};
// IAgileObject (a marker: no methods of its own)
struct IAgile {
  LH_IID(0x94ea2b94, 0xe9cc, 0x49e0, 0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90)
};

// Windows.Devices.Bluetooth
struct IBluetoothLEDeviceStatics : IInspectable {
  LH_IID(0xc8cf1a19, 0xf0b6, 0x4bf0, 0x86, 0x89, 0x41, 0x30, 0x3d, 0xe2, 0xd9, 0xf4)
  virtual HRESULT STDMETHODCALLTYPE FromIdAsync(HSTRING, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE FromBluetoothAddressAsync(UINT64, IAsyncOperation**) = 0;
};
struct IBluetoothLEDevice : IInspectable {
  LH_IID(0xb5ee2f7b, 0x4ad8, 0x4642, 0xac, 0x48, 0x80, 0xa0, 0xb5, 0x00, 0xe8, 0x87)
  virtual HRESULT STDMETHODCALLTYPE get_DeviceId(HSTRING*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Name(HSTRING*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_GattServices(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_ConnectionStatus(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_BluetoothAddress(UINT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGattService(GUID, IInspectable**) = 0;
};
struct IBluetoothLEDevice3 : IInspectable {
  LH_IID(0xaee9e493, 0x44ac, 0x40dc, 0xaf, 0x33, 0xb2, 0xc1, 0x3c, 0x01, 0xca, 0x46)
  virtual HRESULT STDMETHODCALLTYPE get_DeviceAccessInformation(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE RequestAccessAsync(IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGattServicesAsync(IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGattServicesWithCacheModeAsync(BluetoothCacheMode, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGattServicesForUuidAsync(GUID, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetGattServicesForUuidWithCacheModeAsync(GUID, BluetoothCacheMode, IAsyncOperation**) = 0;
};
struct IBluetoothAdapterStatics : IInspectable {
  LH_IID(0x8b02fb6a, 0xac4c, 0x4741, 0x86, 0x61, 0x8e, 0xab, 0x7d, 0x17, 0xea, 0x9f)
  virtual HRESULT STDMETHODCALLTYPE GetDeviceSelector(HSTRING*) = 0;
  virtual HRESULT STDMETHODCALLTYPE FromIdAsync(HSTRING, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDefaultAsync(IAsyncOperation**) = 0;
};
struct IBluetoothAdapter : IInspectable {
  LH_IID(0x7974f04c, 0x5f7a, 0x4a34, 0x92, 0x25, 0xa8, 0x55, 0xf8, 0x4b, 0x1a, 0x8b)
  virtual HRESULT STDMETHODCALLTYPE get_DeviceId(HSTRING*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_BluetoothAddress(UINT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_IsClassicSupported(boolean*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_IsLowEnergySupported(boolean*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_IsPeripheralRoleSupported(boolean*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_IsCentralRoleSupported(boolean*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_IsAdvertisementOffloadSupported(boolean*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetRadioAsync(IAsyncOperation**) = 0;
};

// Windows.Devices.Radios
struct IRadio : IInspectable {
  LH_IID(0x252118df, 0xb33e, 0x416a, 0x87, 0x5f, 0x1c, 0xf3, 0x8a, 0xe2, 0xd8, 0x3e)
  virtual HRESULT STDMETHODCALLTYPE SetStateAsync(RadioState, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE add_StateChanged(IInspectable*, EventToken*) = 0;
  virtual HRESULT STDMETHODCALLTYPE remove_StateChanged(EventToken) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_State(RadioState*) = 0;
};

// Windows.Devices.Bluetooth.GenericAttributeProfile
struct IGattDeviceServicesResult : IInspectable {
  LH_IID(0x171dd3ee, 0x016d, 0x419d, 0x83, 0x8a, 0x57, 0x6c, 0xf4, 0x75, 0xa3, 0xd8)
  virtual HRESULT STDMETHODCALLTYPE get_Status(GattCommunicationStatus*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_ProtocolError(IReferenceByte**) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Services(IVectorView**) = 0;
};
struct IGattDeviceService : IInspectable {
  LH_IID(0xac7b7c05, 0xb33c, 0x47cf, 0x99, 0x0f, 0x6b, 0x8f, 0x55, 0x77, 0xdf, 0x71)
};
struct IGattDeviceService3 : IInspectable {
  LH_IID(0xb293a950, 0x0c53, 0x437c, 0xa9, 0xb3, 0x5c, 0x32, 0x10, 0xc6, 0xe5, 0x69)
  virtual HRESULT STDMETHODCALLTYPE get_DeviceAccessInformation(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Session(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_SharingMode(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE RequestAccessAsync(IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE OpenAsync(int, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCharacteristicsAsync(IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCharacteristicsWithCacheModeAsync(BluetoothCacheMode, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCharacteristicsForUuidAsync(GUID, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCharacteristicsForUuidWithCacheModeAsync(GUID, BluetoothCacheMode, IAsyncOperation**) = 0;
};
struct IGattCharacteristicsResult : IInspectable {
  LH_IID(0x1194945c, 0xb257, 0x4f3e, 0x9d, 0xb7, 0xf6, 0x8b, 0xc9, 0xa9, 0xae, 0xf2)
  virtual HRESULT STDMETHODCALLTYPE get_Status(GattCommunicationStatus*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_ProtocolError(IReferenceByte**) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Characteristics(IVectorView**) = 0;
};
struct IGattCharacteristic : IInspectable {
  LH_IID(0x59cb50c1, 0x5934, 0x4f68, 0xa1, 0x98, 0xeb, 0x86, 0x4f, 0xa4, 0x4e, 0x6b)
  virtual HRESULT STDMETHODCALLTYPE GetDescriptors(GUID, IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_CharacteristicProperties(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_ProtectionLevel(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE put_ProtectionLevel(int) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_UserDescription(HSTRING*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Uuid(GUID*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_AttributeHandle(UINT16*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_PresentationFormats(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE ReadValueAsync(IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE ReadValueWithCacheModeAsync(BluetoothCacheMode, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE WriteValueAsync(IInspectable*, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE WriteValueWithOptionAsync(IInspectable*, GattWriteOption, IAsyncOperation**) = 0;
};
struct IGattCharacteristic3 : IInspectable {
  LH_IID(0x3f3c663e, 0x93d4, 0x406b, 0xb8, 0x17, 0xdb, 0x81, 0xf8, 0xed, 0x53, 0xb3)
  virtual HRESULT STDMETHODCALLTYPE GetDescriptorsAsync(IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDescriptorsWithCacheModeAsync(BluetoothCacheMode, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDescriptorsForUuidAsync(GUID, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDescriptorsForUuidWithCacheModeAsync(GUID, BluetoothCacheMode, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE WriteValueWithResultAsync(IInspectable*, IAsyncOperation**) = 0;
  virtual HRESULT STDMETHODCALLTYPE WriteValueWithResultAndOptionAsync(IInspectable*, GattWriteOption, IAsyncOperation**) = 0;
};
struct IGattReadResult : IInspectable {
  LH_IID(0x63a66f08, 0x1aea, 0x4c4c, 0xa5, 0x0f, 0x97, 0xba, 0xe4, 0x74, 0xb3, 0x48)
  virtual HRESULT STDMETHODCALLTYPE get_Status(GattCommunicationStatus*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Value(IInspectable**) = 0;
};
struct IGattWriteResult : IInspectable {
  LH_IID(0x4991ddb1, 0xcb2b, 0x44f7, 0x99, 0xfc, 0xd2, 0x9a, 0x28, 0x71, 0xdc, 0x9b)
  virtual HRESULT STDMETHODCALLTYPE get_Status(GattCommunicationStatus*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_ProtocolError(IReferenceByte**) = 0;
};

// Windows.Devices.Bluetooth.Advertisement
struct IBluetoothLEAdvertisement : IInspectable {
  LH_IID(0x066fb2b7, 0x33d1, 0x4e7d, 0x83, 0x67, 0xcf, 0x81, 0xd0, 0xf7, 0x96, 0x53)
  virtual HRESULT STDMETHODCALLTYPE get_Flags(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE put_Flags(IInspectable*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_LocalName(HSTRING*) = 0;
};
struct IBluetoothLEAdvertisementReceivedEventArgs : IInspectable {
  LH_IID(0x27987ddf, 0xe596, 0x41be, 0x8d, 0x43, 0x9e, 0x67, 0x31, 0xd4, 0xa9, 0x13)
  virtual HRESULT STDMETHODCALLTYPE get_RawSignalStrengthInDBm(INT16*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_BluetoothAddress(UINT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_AdvertisementType(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Timestamp(INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Advertisement(IBluetoothLEAdvertisement**) = 0;
};
struct IBluetoothLEAdvertisementWatcher : IInspectable {
  LH_IID(0xa6ac336f, 0xf3d3, 0x4297, 0x8d, 0x6c, 0xc8, 0x1e, 0xa6, 0x62, 0x3f, 0x40)
  virtual HRESULT STDMETHODCALLTYPE get_MinSamplingInterval(INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_MaxSamplingInterval(INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_MinOutOfRangeTimeout(INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_MaxOutOfRangeTimeout(INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_Status(int*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_ScanningMode(BluetoothLEScanningMode*) = 0;
  virtual HRESULT STDMETHODCALLTYPE put_ScanningMode(BluetoothLEScanningMode) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_SignalStrengthFilter(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE put_SignalStrengthFilter(IInspectable*) = 0;
  virtual HRESULT STDMETHODCALLTYPE get_AdvertisementFilter(IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE put_AdvertisementFilter(IInspectable*) = 0;
  virtual HRESULT STDMETHODCALLTYPE Start() = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop() = 0;
  virtual HRESULT STDMETHODCALLTYPE add_Received(IUnknown*, EventToken*) = 0;
  virtual HRESULT STDMETHODCALLTYPE remove_Received(EventToken) = 0;
};
// TypedEventHandler<BluetoothLEAdvertisementWatcher, BluetoothLEAdvertisementReceivedEventArgs>
struct IReceivedHandler : IUnknown {
  LH_IID(0x90eb4eca, 0xd465, 0x5ea0, 0xa6, 0x1c, 0x03, 0x3c, 0x8c, 0x5e, 0xce, 0xf2)
  virtual HRESULT STDMETHODCALLTYPE Invoke(IBluetoothLEAdvertisementWatcher*, IBluetoothLEAdvertisementReceivedEventArgs*) = 0;
};

// Windows.Security.Cryptography (bytes to and from IBuffer)
struct ICryptographicBufferStatics : IInspectable {
  LH_IID(0x320b7e22, 0x3cb0, 0x4cdf, 0x86, 0x63, 0x1d, 0x28, 0x91, 0x00, 0x65, 0xeb)
  virtual HRESULT STDMETHODCALLTYPE Compare(IInspectable*, IInspectable*, boolean*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GenerateRandom(UINT32, IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GenerateRandomNumber(UINT32*) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateFromByteArray(UINT32, BYTE*, IInspectable**) = 0;
  virtual HRESULT STDMETHODCALLTYPE CopyToByteArray(IInspectable*, UINT32*, BYTE**) = 0;
};

#undef LH_IID
}  // namespace abi

// ---- helpers ----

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
    return p && SUCCEEDED(p->QueryInterface(U::iid, reinterpret_cast<void**>(out->Put())));
  }
};

// QueryInterface of any object for one of the interfaces above
template <class U>
bool Query(IUnknown* object, Ptr<U>* out) {
  return object && SUCCEEDED(object->QueryInterface(U::iid, reinterpret_cast<void**>(out->Put())));
}

struct HStr {
  HSTRING h = nullptr;
  explicit HStr(const wchar_t* s) { WindowsCreateString(s, UINT32(std::wcslen(s)), &h); }
  ~HStr() { if (h) WindowsDeleteString(h); }
};

inline void InitThread() { RoInitialize(RO_INIT_MULTITHREADED); }   // already done on this thread: fine

template <class I>
bool Factory(const wchar_t* cls, Ptr<I>* out) {
  HStr name(cls);
  return SUCCEEDED(RoGetActivationFactory(name.h, I::iid, reinterpret_cast<void**>(out->Put())));
}

// Waits for an IAsyncOperation and takes its result (an interface pointer or a value, through result); releases op.
inline bool Await(abi::IAsyncOperation* op, void* result, int timeoutMs = 30000) {
  if (!op) return false;
  Ptr<abi::IAsyncInfo> info;
  if (!Query(op, &info)) { op->Release(); return false; }
  abi::AsyncStatus status = abi::Started;
  for (int waited = 0; waited < timeoutMs; waited += 5) {
    if (FAILED(info->get_Status(&status)) || status != abi::Started) break;
    Sleep(5);
  }
  bool ok = false;
  if (status == abi::Completed) ok = SUCCEEDED(op->GetResults(result));
  else if (status == abi::Started) info->Cancel();
  op->Release();
  return ok;
}

// An async operation's object result as interface U
template <class U>
bool AwaitAs(abi::IAsyncOperation* op, Ptr<U>* out, int timeoutMs = 30000) {
  IInspectable* object = nullptr;
  if (!Await(op, &object, timeoutMs) || !object) return false;
  const bool ok = Query(object, out);
  object->Release();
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

inline bool ToBuffer(const std::string& data, IInspectable** out) {
  Ptr<abi::ICryptographicBufferStatics> cb;
  if (!Factory(L"Windows.Security.Cryptography.CryptographicBuffer", &cb)) return false;
  return SUCCEEDED(cb->CreateFromByteArray(UINT32(data.size()), reinterpret_cast<BYTE*>(const_cast<char*>(data.data())), out));
}

inline bool FromBuffer(IInspectable* buffer, std::string* out) {
  Ptr<abi::ICryptographicBufferStatics> cb;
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
  Ptr<abi::IBluetoothAdapterStatics> statics;
  if (!Factory(L"Windows.Devices.Bluetooth.BluetoothAdapter", &statics)) return false;
  abi::IAsyncOperation* op = nullptr;
  statics->GetDefaultAsync(&op);
  Ptr<abi::IBluetoothAdapter> adapter;
  boolean le = false;
  if (!AwaitAs(op, &adapter, 5000) || FAILED(adapter->get_IsLowEnergySupported(&le)) || !le) return false;
  abi::IAsyncOperation* rop = nullptr;
  adapter->GetRadioAsync(&rop);
  Ptr<abi::IRadio> radio;
  abi::RadioState state = abi::RadioUnknown;
  if (AwaitAs(rop, &radio, 5000) && SUCCEEDED(radio->get_State(&state))) return state == abi::RadioOn;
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
    watcher_->put_ScanningMode(abi::Active);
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
  class Received : public abi::IReceivedHandler {
   public:
    explicit Received(Scanner* s) : s_(s) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
      if (IsEqualGUID(iid, IID_IUnknown) || IsEqualGUID(iid, abi::IAgile::iid) || IsEqualGUID(iid, abi::IReceivedHandler::iid)) {
        *out = static_cast<abi::IReceivedHandler*>(this);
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
    HRESULT STDMETHODCALLTYPE Invoke(abi::IBluetoothLEAdvertisementWatcher*, abi::IBluetoothLEAdvertisementReceivedEventArgs* args) override {
      UINT64 address = 0;
      INT16 rssi = 0;
      args->get_BluetoothAddress(&address);
      args->get_RawSignalStrengthInDBm(&rssi);
      std::string name;
      Ptr<abi::IBluetoothLEAdvertisement> ad;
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
  Ptr<abi::IBluetoothLEAdvertisementWatcher> watcher_;
  abi::EventToken token_{};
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
    Ptr<abi::IBluetoothLEDeviceStatics> statics;
    if (!Factory(L"Windows.Devices.Bluetooth.BluetoothLEDevice", &statics)) { *error = "Bluetooth LE isn't available"; return false; }
    abi::IAsyncOperation* op = nullptr;
    statics->FromBluetoothAddressAsync(address, &op);
    if (!AwaitAs(op, &device_)) { *error = "Lighthouse not found"; return false; }
    return true;
  }

  bool Read(const char* service, const char* chr, int cache, std::string* out, std::string* error) {
    abi::IGattCharacteristic* c = Characteristic(service, chr, cache, error);
    if (!c) return false;
    abi::IAsyncOperation* op = nullptr;
    c->ReadValueWithCacheModeAsync(abi::Uncached, &op);
    Ptr<abi::IGattReadResult> result;
    abi::GattCommunicationStatus status = abi::GattUnreachable;
    if (!AwaitAs(op, &result) || FAILED(result->get_Status(&status)) || status != abi::GattSuccess) {
      *error = "read failed";
      return false;
    }
    Ptr<IInspectable> value;
    result->get_Value(value.Put());
    if (!FromBuffer(value.p, out)) { *error = "read failed"; return false; }
    return true;
  }

  // 0: written; an ATT error code; -1: failed some other way (error says how). withResponse: the device confirms it.
  int Write(const char* service, const char* chr, int cache, const std::string& data, bool withResponse, std::string* error) {
    abi::IGattCharacteristic* c = Characteristic(service, chr, cache, error);
    if (!c) return -1;
    Ptr<IInspectable> buffer;
    if (!ToBuffer(data, buffer.Put())) { *error = "out of memory"; return -1; }
    const abi::GattWriteOption option = withResponse ? abi::WriteWithResponse : abi::WriteWithoutResponse;
    Ptr<abi::IGattCharacteristic3> c3;
    if (!Query(c, &c3)) {
      // before Windows 10 1709: no ATT error code, only success or not
      abi::IAsyncOperation* op = nullptr;
      c->WriteValueWithOptionAsync(buffer.p, option, &op);
      abi::GattCommunicationStatus status = abi::GattUnreachable;
      if (!Await(op, &status) || status != abi::GattSuccess) { *error = "write failed"; return -1; }
      return 0;
    }
    abi::IAsyncOperation* op = nullptr;
    c3->WriteValueWithResultAndOptionAsync(buffer.p, option, &op);
    Ptr<abi::IGattWriteResult> result;
    abi::GattCommunicationStatus status = abi::GattUnreachable;
    if (!AwaitAs(op, &result) || FAILED(result->get_Status(&status))) {
      *error = "lost the connection";
      return -1;
    }
    if (status == abi::GattSuccess) return 0;
    if (status == abi::GattProtocolError) {
      Ptr<abi::IReferenceByte> code;
      BYTE att = 0;
      if (SUCCEEDED(result->get_ProtocolError(code.Put())) && code && SUCCEEDED(code->get_Value(&att))) return att;
    }
    *error = status == abi::GattAccessDenied ? "access denied" : "unreachable";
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
  static void CloseObject(IUnknown* object) {
    Ptr<abi::IClosable> closable;
    if (Query(object, &closable)) closable->Close();
  }

  IInspectable* Service(const char* uuid, int cache, std::string* error) {
    auto have = services_.find(uuid);
    if (have != services_.end()) return have->second.p;
    if (!device_) { *error = "not open"; return nullptr; }
    GUID g;
    ParseGuid(uuid, &g);
    Ptr<IInspectable>& s = services_[uuid];
    Ptr<abi::IBluetoothLEDevice3> d3;
    if (device_.As(&d3)) {
      abi::IAsyncOperation* op = nullptr;
      d3->GetGattServicesForUuidWithCacheModeAsync(g, cache ? abi::Uncached : abi::Cached, &op);
      Ptr<abi::IGattDeviceServicesResult> result;
      abi::GattCommunicationStatus status = abi::GattUnreachable;
      Ptr<abi::IVectorView> list;
      UINT32 n = 0;
      if (AwaitAs(op, &result) && SUCCEEDED(result->get_Status(&status)) && status == abi::GattSuccess &&
          SUCCEEDED(result->get_Services(list.Put())) && list && SUCCEEDED(list->get_Size(&n)) && n)
        list->GetAt(0, s.Put());
    }
    if (!s) device_->GetGattService(g, s.Put());   // older Windows: from what's cached
    if (!s) {
      services_.erase(uuid);
      *error = "service not found";
      return nullptr;
    }
    return s.p;
  }

  abi::IGattCharacteristic* Characteristic(const char* service, const char* chr, int cache, std::string* error) {
    auto have = chars_.find(chr);
    if (have != chars_.end()) return have->second.p;
    IInspectable* s = Service(service, cache, error);
    if (!s) return nullptr;
    GUID g;
    ParseGuid(chr, &g);
    Ptr<abi::IGattDeviceService3> s3;
    Ptr<abi::IGattCharacteristic>& c = chars_[chr];
    if (Query(s, &s3)) {
      abi::IAsyncOperation* op = nullptr;
      s3->GetCharacteristicsForUuidWithCacheModeAsync(g, cache ? abi::Uncached : abi::Cached, &op);
      Ptr<abi::IGattCharacteristicsResult> result;
      abi::GattCommunicationStatus status = abi::GattUnreachable;
      Ptr<abi::IVectorView> list;
      UINT32 n = 0;
      Ptr<IInspectable> first;
      if (AwaitAs(op, &result) && SUCCEEDED(result->get_Status(&status)) && status == abi::GattSuccess &&
          SUCCEEDED(result->get_Characteristics(list.Put())) && list && SUCCEEDED(list->get_Size(&n)) && n &&
          SUCCEEDED(list->GetAt(0, first.Put())))
        Query(first.p, &c);
    }
    if (!c) {
      chars_.erase(chr);
      *error = "characteristic not found";
      return nullptr;
    }
    return c.p;
  }

  Ptr<abi::IBluetoothLEDevice> device_;
  std::map<std::string, Ptr<IInspectable>> services_;
  std::map<std::string, Ptr<abi::IGattCharacteristic>> chars_;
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
