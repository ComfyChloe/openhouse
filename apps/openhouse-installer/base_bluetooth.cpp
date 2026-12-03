#include "base_bluetooth.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

#include <zlib.h>

#include "common/i18n.hpp"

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
#else
#include <dlfcn.h>
#endif

namespace openhouse::installer {
namespace {

constexpr const char* kOtaService = "9e5d1e47-5c13-43a0-8635-82ad38a1386f";
constexpr const char* kControl = "e3dd50bf-f7a7-4e99-838e-570a086c666b";
constexpr const char* kData = "92e86c7a-d961-4091-b74f-2409e72efe36";
constexpr const char* kAppInfo = "347f7608-2e2d-47eb-913b-75d4edc4de3b";
constexpr const char* kPowerService = "0000cb00-0000-1000-8000-00805f9b34fb";
constexpr const char* kPower = "0000cb01-0000-1000-8000-00805f9b34fb";
constexpr size_t kChunk = 20;
constexpr const char* kNamePrefix = "HTC BS ";   // 1.0 stations; 2.0 ones are "LHB-..."

// One connection to a station.
class Link {
 public:
  virtual ~Link() = default;
  virtual bool Connect(std::string* error) = 0;
  virtual bool Read(const char* service, const char* chr, std::string* out, std::string* error) = 0;
  // 0: written; an ATT error code; -1: failed some other way (error says how)
  virtual int Write(const char* service, const char* chr, const std::string& data, std::string* error) = 0;
  virtual void Disconnect() = 0;
};

// HTC's app: a command it took answers ATT error 1.
bool Took(Link& l, const char* service, const char* chr, const std::string& data, std::string* error) {
  std::string e;
  const int att = l.Write(service, chr, data, &e);
  if (att == 1) return true;
  *error = att < 0 ? e : att == 0 ? TR("the base station refused the update") : lh::i18n::Fmt(TR("Bluetooth error %d"), att);
  return false;
}

std::string U32(uint8_t cmd, uint32_t v) {
  return std::string{char(cmd), char(v & 0xff), char((v >> 8) & 0xff), char((v >> 16) & 0xff), char(v >> 24)};
}

bool RunUpdate(Link& l, const std::string& image, const std::string& version, const std::function<void(float)>& progress,
               std::string* error) {
  std::string info;
  if (!l.Read(kOtaService, kAppInfo, &info, error)) return false;
  if (info.size() < 4 || uint8_t(info[2]) >= 3) {
    *error = TR("this base station's Bluetooth firmware can't do it (needs HTC's)");
    return false;
  }
  std::string e;
  if (l.Write(kPowerService, kPower, std::string("\x16\x04", 2) + version, &e) < 0) { *error = e; return false; }
  if (!Took(l, kOtaService, kControl, std::string(1, '\0'), error)) return false;
  if (!Took(l, kOtaService, kControl, U32(2, uint32_t(image.size())), error)) return false;
  for (size_t off = 0; off < image.size(); off += kChunk) {
    if (!Took(l, kOtaService, kData, image.substr(off, kChunk), error)) return false;
    if (off % (kChunk * 30) == 0) progress(0.97f * float(off) / float(image.size()));
  }
  const uint32_t crc = uint32_t(crc32(0, reinterpret_cast<const Bytef*>(image.data()), uInt(image.size())));
  if (!Took(l, kOtaService, kControl, U32(3, crc), error)) return false;
  if (!Took(l, kOtaService, kControl, std::string(1, '\x04'), error)) return false;
  progress(1.0f);
  return true;
}

// ================================================================ Linux: BlueZ ================================
#ifndef _WIN32

// libdbus-1, loaded at runtime: what's needed of its API (its structs only as big as they are, or bigger).
struct DError {
  const char* name;
  const char* message;
  unsigned int bits;
  void* padding;
  char slack[32];
};
struct DIter { alignas(8) unsigned char data[128]; };
constexpr int kSystemBus = 1;
constexpr int T_INVALID = 0, T_BYTE = 'y', T_BOOL = 'b', T_INT16 = 'n', T_INT32 = 'i', T_UINT32 = 'u', T_STRING = 's',
              T_PATH = 'o', T_ARRAY = 'a', T_VARIANT = 'v', T_ENTRY = 'e';

struct DBus {
  bool ok = false;
  int (*threads_init_default)();
  void (*error_init)(DError*);
  void (*error_free)(DError*);
  int (*error_is_set)(const DError*);
  void* (*bus_get_private)(int, DError*);
  void (*connection_close)(void*);
  void (*connection_unref)(void*);
  void (*set_exit_on_disconnect)(void*, int);
  void* (*new_method_call)(const char*, const char*, const char*, const char*);
  void (*message_unref)(void*);
  void* (*send_block)(void*, void*, int, DError*);
  void (*iter_init_append)(void*, DIter*);
  int (*append_basic)(DIter*, int, const void*);
  int (*append_fixed_array)(DIter*, int, const void*, int);
  int (*open_container)(DIter*, int, const char*, DIter*);
  int (*close_container)(DIter*, DIter*);
  int (*iter_init)(void*, DIter*);
  int (*arg_type)(DIter*);
  void (*recurse)(DIter*, DIter*);
  int (*next)(DIter*);
  void (*get_basic)(DIter*, void*);
  void (*get_fixed_array)(DIter*, void*, int*);

  DBus() {
    void* h = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!h) return;
    bool all = true;
    auto load = [&](auto& fn, const char* name) {
      fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(dlsym(h, name));
      all = all && fn;
    };
    load(threads_init_default, "dbus_threads_init_default");
    load(error_init, "dbus_error_init");
    load(error_free, "dbus_error_free");
    load(error_is_set, "dbus_error_is_set");
    load(bus_get_private, "dbus_bus_get_private");
    load(connection_close, "dbus_connection_close");
    load(connection_unref, "dbus_connection_unref");
    load(set_exit_on_disconnect, "dbus_connection_set_exit_on_disconnect");
    load(new_method_call, "dbus_message_new_method_call");
    load(message_unref, "dbus_message_unref");
    load(send_block, "dbus_connection_send_with_reply_and_block");
    load(iter_init_append, "dbus_message_iter_init_append");
    load(append_basic, "dbus_message_iter_append_basic");
    load(append_fixed_array, "dbus_message_iter_append_fixed_array");
    load(open_container, "dbus_message_iter_open_container");
    load(close_container, "dbus_message_iter_close_container");
    load(iter_init, "dbus_message_iter_init");
    load(arg_type, "dbus_message_iter_get_arg_type");
    load(recurse, "dbus_message_iter_recurse");
    load(next, "dbus_message_iter_next");
    load(get_basic, "dbus_message_iter_get_basic");
    load(get_fixed_array, "dbus_message_iter_get_fixed_array");
    if (all) {
      threads_init_default();
      ok = true;
    }
  }
};

DBus& D() {
  static DBus d;
  return d;
}

// A private system bus connection (its own: a flash on each station's thread, the scan on another).
class Bus {
 public:
  Bus() {
    if (!D().ok) { error_ = "libdbus-1 not found"; return; }
    DError e;
    D().error_init(&e);
    conn_ = D().bus_get_private(kSystemBus, &e);
    if (!conn_) {
      error_ = e.message ? e.message : "no system bus";
      D().error_free(&e);
      return;
    }
    D().set_exit_on_disconnect(conn_, 0);
  }
  ~Bus() {
    if (conn_) {
      D().connection_close(conn_);
      D().connection_unref(conn_);
    }
  }
  Bus(const Bus&) = delete;
  Bus& operator=(const Bus&) = delete;
  explicit operator bool() const { return conn_ != nullptr; }
  const std::string& Error() const { return error_; }

  // A method call to BlueZ; the reply (unref it), or null with error / errorName set.
  void* Call(const std::string& path, const char* iface, const char* method, const std::function<void(DIter*)>& args,
             int timeoutMs, std::string* error, std::string* errorName = nullptr) {
    void* msg = D().new_method_call("org.bluez", path.c_str(), iface, method);
    if (!msg) { *error = "out of memory"; return nullptr; }
    if (args) {
      DIter it;
      D().iter_init_append(msg, &it);
      args(&it);
    }
    DError e;
    D().error_init(&e);
    void* reply = D().send_block(conn_, msg, timeoutMs, &e);
    D().message_unref(msg);
    if (!reply) {
      *error = e.message ? e.message : "D-Bus call failed";
      if (errorName) *errorName = e.name ? e.name : "";
      D().error_free(&e);
    }
    return reply;
  }

 private:
  void* conn_ = nullptr;
  std::string error_;
};

// Appends a{sv} with string values ({} when empty).
void AppendOptions(DIter* it, const std::vector<std::pair<const char*, const char*>>& options) {
  DIter dict;
  D().open_container(it, T_ARRAY, "{sv}", &dict);
  for (const auto& [key, value] : options) {
    DIter entry, var;
    D().open_container(&dict, T_ENTRY, nullptr, &entry);
    D().append_basic(&entry, T_STRING, &key);
    D().open_container(&entry, T_VARIANT, "s", &var);
    D().append_basic(&var, T_STRING, &value);
    D().close_container(&entry, &var);
    D().close_container(&dict, &entry);
  }
  D().close_container(it, &dict);
}

struct Value {
  std::string s;
  int64_t i = 0;
  bool have = false;
};
using Props = std::map<std::string, Value>;                      // property -> value
using Objects = std::map<std::string, std::map<std::string, Props>>;  // path -> interface -> properties

Props ParseProps(DIter* arr) {
  Props out;
  while (D().arg_type(arr) == T_ENTRY) {
    DIter entry, var;
    D().recurse(arr, &entry);
    const char* key = nullptr;
    D().get_basic(&entry, &key);
    D().next(&entry);
    D().recurse(&entry, &var);
    Value v;
    switch (D().arg_type(&var)) {
      case T_STRING:
      case T_PATH: { const char* s = nullptr; D().get_basic(&var, &s); v.s = s ? s : ""; v.have = true; break; }
      case T_BOOL:
      case T_UINT32: { uint32_t x = 0; D().get_basic(&var, &x); v.i = x; v.have = true; break; }
      case T_INT32: { int32_t x = 0; D().get_basic(&var, &x); v.i = x; v.have = true; break; }
      case T_INT16: { int16_t x = 0; D().get_basic(&var, &x); v.i = x; v.have = true; break; }
      case T_BYTE: { uint8_t x = 0; D().get_basic(&var, &x); v.i = x; v.have = true; break; }
      default: break;
    }
    if (key && v.have) out[key] = v;
    D().next(arr);
  }
  return out;
}

bool ManagedObjects(Bus& bus, Objects* out, std::string* error) {
  void* reply = bus.Call("/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", nullptr, 10000, error);
  if (!reply) return false;
  DIter top, arr;
  D().iter_init(reply, &top);
  if (D().arg_type(&top) == T_ARRAY) {
    D().recurse(&top, &arr);
    while (D().arg_type(&arr) == T_ENTRY) {
      DIter entry, ifaces;
      D().recurse(&arr, &entry);
      const char* path = nullptr;
      D().get_basic(&entry, &path);
      D().next(&entry);
      D().recurse(&entry, &ifaces);
      auto& obj = (*out)[path ? path : ""];
      while (D().arg_type(&ifaces) == T_ENTRY) {
        DIter ie, props;
        D().recurse(&ifaces, &ie);
        const char* name = nullptr;
        D().get_basic(&ie, &name);
        D().next(&ie);
        D().recurse(&ie, &props);
        obj[name ? name : ""] = ParseProps(&props);
        D().next(&ifaces);
      }
      D().next(&arr);
    }
  }
  D().message_unref(reply);
  return true;
}

std::string PoweredAdapter(const Objects& objects) {
  for (const auto& [path, ifaces] : objects) {
    const auto a = ifaces.find("org.bluez.Adapter1");
    if (a == ifaces.end()) continue;
    const auto p = a->second.find("Powered");
    if (p != a->second.end() && p->second.i) return path;
  }
  return {};
}

class LinuxLink : public Link {
 public:
  explicit LinuxLink(std::string device) : device_(std::move(device)) {}
  ~LinuxLink() override { Disconnect(); }

  bool Connect(std::string* error) override {
    if (!bus_) { *error = bus_.Error(); return false; }
    // BlueZ answers "In Progress" or a failure now and then on a first try
    std::string e, name;
    bool connected = false;
    for (int attempt = 0; attempt < 4 && !connected; ++attempt) {
      if (void* r = bus_.Call(device_, "org.bluez.Device1", "Connect", nullptr, 30000, &e, &name)) {
        D().message_unref(r);
        connected = true;
      } else if (name == "org.bluez.Error.AlreadyConnected") {
        connected = true;
      } else {
        std::this_thread::sleep_for(std::chrono::seconds(1));
      }
    }
    if (!connected) { *error = e; return false; }
    connected_ = true;
    // the services, once BlueZ has them (it can take 10-30 s on a first connection)
    for (int i = 0; i < 450; ++i) {
      Objects objects;
      if (!ManagedObjects(bus_, &objects, error)) return false;
      const auto dev = objects.find(device_);
      bool resolved = false;
      if (dev != objects.end()) {
        const auto d = dev->second.find("org.bluez.Device1");
        if (d != dev->second.end()) {
          const auto r = d->second.find("ServicesResolved");
          resolved = r != d->second.end() && r->second.i;
        }
      }
      if (resolved) {
        chars_.clear();
        for (const auto& [path, ifaces] : objects) {
          if (path.rfind(device_ + "/", 0) != 0) continue;
          const auto c = ifaces.find("org.bluez.GattCharacteristic1");
          if (c == ifaces.end()) continue;
          const auto u = c->second.find("UUID");
          if (u != c->second.end()) chars_[u->second.s] = path;
        }
        if (chars_.count(kControl) && chars_.count(kData) && chars_.count(kAppInfo) && chars_.count(kPower)) return true;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    *error = TR("the base station's update service wasn't found");
    return false;
  }

  bool Read(const char*, const char* chr, std::string* out, std::string* error) override {
    const auto c = chars_.find(chr);
    if (c == chars_.end()) { *error = "no characteristic"; return false; }
    void* reply = bus_.Call(c->second, "org.bluez.GattCharacteristic1", "ReadValue",
                            [](DIter* it) { AppendOptions(it, {}); }, 10000, error);
    if (!reply) return false;
    DIter top, arr;
    D().iter_init(reply, &top);
    out->clear();
    if (D().arg_type(&top) == T_ARRAY) {
      D().recurse(&top, &arr);
      const char* bytes = nullptr;
      int n = 0;
      D().get_fixed_array(&arr, &bytes, &n);
      if (bytes && n > 0) out->assign(bytes, size_t(n));
    }
    D().message_unref(reply);
    return true;
  }

  int Write(const char*, const char* chr, const std::string& data, std::string* error) override {
    const auto c = chars_.find(chr);
    if (c == chars_.end()) { *error = "no characteristic"; return -1; }
    void* reply = bus_.Call(c->second, "org.bluez.GattCharacteristic1", "WriteValue",
                            [&](DIter* it) {
                              DIter arr;
                              D().open_container(it, T_ARRAY, "y", &arr);
                              const char* p = data.data();
                              D().append_fixed_array(&arr, T_BYTE, &p, int(data.size()));
                              D().close_container(it, &arr);
                              AppendOptions(it, {{"type", "request"}});
                            },
                            10000, error);
    if (reply) {
      D().message_unref(reply);
      return 0;
    }
    // "Operation failed with ATT error: 0x01"
    const auto at = error->find("ATT error: 0x");
    if (at != std::string::npos) return int(std::strtol(error->c_str() + at + 13, nullptr, 16));
    return -1;
  }

  void Disconnect() override {
    if (!connected_) return;
    connected_ = false;
    std::string e;
    if (void* r = bus_.Call(device_, "org.bluez.Device1", "Disconnect", nullptr, 5000, &e)) D().message_unref(r);
  }

 private:
  std::string device_;
  Bus bus_;
  bool connected_ = false;
  std::map<std::string, std::string> chars_;   // UUID -> object path
};

std::mutex g_scanMutex;
std::unique_ptr<Bus> g_scanBus;   // discovery runs as long as the connection that started it

std::unique_ptr<Link> MakeLink(const BleStation& s) { return std::make_unique<LinuxLink>(s.id); }

#else
// ================================================================ Windows: WinRT ==============================
using namespace ABI::Windows::Foundation;
using namespace ABI::Windows::Foundation::Collections;
using namespace ABI::Windows::Devices::Bluetooth;
using namespace ABI::Windows::Devices::Bluetooth::Advertisement;
using namespace ABI::Windows::Devices::Bluetooth::GenericAttributeProfile;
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

void InitThread() { RoInitialize(RO_INIT_MULTITHREADED); }   // already done on this thread: fine

template <class I>
bool Factory(const wchar_t* cls, Ptr<I>* out) {
  HStr name(cls);
  return SUCCEEDED(RoGetActivationFactory(name.h, __uuidof(I), reinterpret_cast<void**>(out->Put())));
}

// Waits for an IAsyncOperation and takes its result.
template <class Op, class R>
bool Await(Op* op, R** result, int timeoutMs = 30000) {
  if (!op) return false;
  Ptr<IAsyncInfo> info;
  if (FAILED(op->QueryInterface(__uuidof(IAsyncInfo), reinterpret_cast<void**>(info.Put())))) { op->Release(); return false; }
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

bool ParseGuid(const char* s, GUID* g) {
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

bool ToBuffer(const std::string& data, IBuffer** out) {
  Ptr<ABI::Windows::Security::Cryptography::ICryptographicBufferStatics> cb;
  if (!Factory(L"Windows.Security.Cryptography.CryptographicBuffer", &cb)) return false;
  return SUCCEEDED(cb->CreateFromByteArray(UINT32(data.size()), reinterpret_cast<BYTE*>(const_cast<char*>(data.data())), out));
}

bool FromBuffer(IBuffer* buffer, std::string* out) {
  Ptr<ABI::Windows::Security::Cryptography::ICryptographicBufferStatics> cb;
  if (!buffer || !Factory(L"Windows.Security.Cryptography.CryptographicBuffer", &cb)) return false;
  UINT32 n = 0;
  BYTE* bytes = nullptr;
  if (FAILED(cb->CopyToByteArray(buffer, &n, &bytes))) return false;
  out->assign(reinterpret_cast<char*>(bytes), n);
  CoTaskMemFree(bytes);
  return true;
}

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
}  // namespace
}  // namespace openhouse::installer
__CRT_UUID_DECL(openhouse::installer::IBluetoothLEDevice3Raw, 0xaee9e493, 0x44ac, 0x40dc, 0xaf, 0x33, 0xb2, 0xc1, 0x3c, 0x01, 0xca, 0x46)
__CRT_UUID_DECL(openhouse::installer::IGattDeviceServicesResultRaw, 0x171dd3ee, 0x016d, 0x419d, 0x83, 0x8a, 0x57, 0x6c, 0xf4, 0x75, 0xa3, 0xd8)
namespace openhouse::installer {
namespace {

constexpr int kUncached = 1;   // BluetoothCacheMode_Uncached

class WinLink : public Link {
 public:
  explicit WinLink(uint64_t address) : address_(address) {}
  ~WinLink() override { Disconnect(); }

  bool Connect(std::string* error) override {
    InitThread();
    Ptr<IBluetoothLEDeviceStatics> statics;
    if (!Factory(L"Windows.Devices.Bluetooth.BluetoothLEDevice", &statics)) { *error = "Bluetooth LE isn't available"; return false; }
    IAsyncOperation<BluetoothLEDevice*>* op = nullptr;
    statics->FromBluetoothAddressAsync(address_, &op);
    if (!Await(op, device_.Put()) || !device_) { *error = TR("the base station wasn't found"); return false; }
    for (const char* s : {kOtaService, kPowerService})
      if (!Service(s, error)) return false;
    return true;
  }

  bool Read(const char* service, const char* chr, std::string* out, std::string* error) override {
    IGattCharacteristic* c = Characteristic(service, chr, error);
    if (!c) return false;
    IAsyncOperation<GattReadResult*>* op = nullptr;
    c->ReadValueWithCacheModeAsync(BluetoothCacheMode_Uncached, &op);
    Ptr<IGattReadResult> result;
    GattCommunicationStatus status = GattCommunicationStatus_Unreachable;
    if (!Await(op, result.Put()) || !result || FAILED(result->get_Status(&status)) || status != GattCommunicationStatus_Success) {
      *error = TR("couldn't read from the base station");
      return false;
    }
    Ptr<IBuffer> value;
    result->get_Value(value.Put());
    return FromBuffer(value.p, out) || (*error = "read failed", false);
  }

  int Write(const char* service, const char* chr, const std::string& data, std::string* error) override {
    IGattCharacteristic* c = Characteristic(service, chr, error);
    if (!c) return -1;
    Ptr<IGattCharacteristic3> c3;
    Ptr<IBuffer> buffer;
    if (FAILED(c->QueryInterface(__uuidof(IGattCharacteristic3), reinterpret_cast<void**>(c3.Put()))) || !ToBuffer(data, buffer.Put())) {
      *error = "Windows 10 1709 or newer is needed";
      return -1;
    }
    IAsyncOperation<GattWriteResult*>* op = nullptr;
    c3->WriteValueWithResultAndOptionAsync(buffer.p, GattWriteOption_WriteWithResponse, &op);
    Ptr<IGattWriteResult> result;
    GattCommunicationStatus status = GattCommunicationStatus_Unreachable;
    if (!Await(op, result.Put()) || !result || FAILED(result->get_Status(&status))) {
      *error = TR("lost the connection to the base station");
      return -1;
    }
    if (status == GattCommunicationStatus_Success) return 0;
    if (status == GattCommunicationStatus_ProtocolError) {
      Ptr<IReference<BYTE>> code;
      BYTE att = 0;
      if (SUCCEEDED(result->get_ProtocolError(code.Put())) && code && SUCCEEDED(code->get_Value(&att))) return att;
    }
    *error = TR("lost the connection to the base station");
    return -1;
  }

  void Disconnect() override {
    chars_.clear();
    for (auto& [uuid, s] : services_) Close(s.p);
    services_.clear();
    Close(device_.p);
    device_.Reset();
  }

 private:
  template <class T>
  static void Close(T* object) {
    Ptr<IClosable> closable;
    if (object && SUCCEEDED(object->QueryInterface(__uuidof(IClosable), reinterpret_cast<void**>(closable.Put())))) closable->Close();
  }

  bool Service(const char* uuid, std::string* error) {
    GUID g;
    ParseGuid(uuid, &g);
    Ptr<IGattDeviceService>& s = services_[uuid];
    Ptr<IBluetoothLEDevice3Raw> d3;
    if (device_.As(&d3)) {
      IAsyncOperationRaw* op = nullptr;
      d3->GetGattServicesForUuidWithCacheModeAsync(g, kUncached, &op);
      Ptr<IGattDeviceServicesResultRaw> result;
      if (op) {
        IInspectable* r = nullptr;
        if (Await(op, &r) && r) {
          r->QueryInterface(__uuidof(IGattDeviceServicesResultRaw), reinterpret_cast<void**>(result.Put()));
          r->Release();
        }
      }
      int status = -1;
      IInspectable* list = nullptr;
      if (result && SUCCEEDED(result->get_Status(&status)) && status == 0 && SUCCEEDED(result->get_Services(&list)) && list) {
        auto* view = reinterpret_cast<IVectorViewRaw*>(list);
        UINT32 n = 0;
        IInspectable* first = nullptr;
        if (SUCCEEDED(view->get_Size(&n)) && n && SUCCEEDED(view->GetAt(0, &first)) && first) {
          first->QueryInterface(__uuidof(IGattDeviceService), reinterpret_cast<void**>(s.Put()));
          first->Release();
        }
        list->Release();
      }
    }
    if (!s) device_->GetGattService(g, s.Put());   // older Windows: from what's cached
    if (!s) { *error = TR("the base station's update service wasn't found"); return false; }
    return true;
  }

  IGattCharacteristic* Characteristic(const char* service, const char* chr, std::string* error) {
    auto have = chars_.find(chr);
    if (have != chars_.end()) return have->second.p;
    auto s = services_.find(service);
    Ptr<IGattDeviceService3> s3;
    if (s == services_.end() || !s->second.As(&s3)) { *error = "Windows 10 1709 or newer is needed"; return nullptr; }
    GUID g;
    ParseGuid(chr, &g);
    IAsyncOperation<GattCharacteristicsResult*>* op = nullptr;
    s3->GetCharacteristicsForUuidWithCacheModeAsync(g, BluetoothCacheMode_Uncached, &op);
    Ptr<IGattCharacteristicsResult> result;
    GattCommunicationStatus status = GattCommunicationStatus_Unreachable;
    Ptr<IVectorView<GattCharacteristic*>> list;
    UINT32 n = 0;
    if (!Await(op, result.Put()) || !result || FAILED(result->get_Status(&status)) || status != GattCommunicationStatus_Success ||
        FAILED(result->get_Characteristics(list.Put())) || !list || FAILED(list->get_Size(&n)) || !n) {
      *error = TR("the base station's update service wasn't found");
      return nullptr;
    }
    Ptr<IGattCharacteristic>& c = chars_[chr];
    list->GetAt(0, c.Put());
    return c.p;
  }

  uint64_t address_;
  Ptr<IBluetoothLEDevice> device_;
  std::map<std::string, Ptr<IGattDeviceService>> services_;
  std::map<std::string, Ptr<IGattCharacteristic>> chars_;
};

struct Heard {
  std::string name;
  int rssi = 0;
  std::chrono::steady_clock::time_point at;
};
std::mutex g_heardMutex;
std::map<uint64_t, Heard> g_heard;

// The advertisement watcher's callback.
using ReceivedHandler = ITypedEventHandler<BluetoothLEAdvertisementWatcher*, BluetoothLEAdvertisementReceivedEventArgs*>;
class Received : public ReceivedHandler {
 public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
    if (iid == __uuidof(IUnknown) || iid == __uuidof(IAgileObject) ||
        iid == __uuidof(ReceivedHandler)) {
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
  HRESULT STDMETHODCALLTYPE Invoke(IBluetoothLEAdvertisementWatcher*, IBluetoothLEAdvertisementReceivedEventArgs* args) override {
    UINT64 address = 0;
    INT16 rssi = 0;
    args->get_BluetoothAddress(&address);
    args->get_RawSignalStrengthInDBm(&rssi);
    std::string name;
    Ptr<IBluetoothLEAdvertisement> ad;
    HSTRING h = nullptr;
    if (SUCCEEDED(args->get_Advertisement(ad.Put())) && ad && SUCCEEDED(ad->get_LocalName(&h)) && h) {
      UINT32 n = 0;
      const wchar_t* w = WindowsGetStringRawBuffer(h, &n);
      for (UINT32 i = 0; i < n; ++i) name += w[i] < 128 ? char(w[i]) : '?';
      WindowsDeleteString(h);
    }
    std::lock_guard l(g_heardMutex);
    Heard& heard = g_heard[address];
    if (!name.empty()) heard.name = name;   // the name comes in the scan response, not in every advertisement
    heard.rssi = rssi;
    heard.at = std::chrono::steady_clock::now();
    return S_OK;
  }

 private:
  std::atomic<ULONG> refs_{1};
};

std::mutex g_scanMutex;
Ptr<IBluetoothLEAdvertisementWatcher> g_watcher;
EventRegistrationToken g_token{};

std::unique_ptr<Link> MakeLink(const BleStation& s) {
  return std::make_unique<WinLink>(std::strtoull(s.id.c_str(), nullptr, 16));
}
#endif

}  // namespace

std::string McuVersionFor(const std::string& fileName) {
  const std::string prefix = "lighthouse_tx_htc_2_0-";
  if (fileName.rfind(prefix, 0) == 0 && fileName.size() >= prefix.size() + 3) {
    const std::string v = fileName.substr(prefix.size(), 3);
    if (std::all_of(v.begin(), v.end(), [](char c) { return c >= '0' && c <= '9'; })) return v;
  }
  return "436";
}

bool FlashBleStation(const BleStation& station, const std::string& image, const std::string& version,
                     const std::function<void(float)>& progress, std::string* error) {
  if (version.size() != 3) { *error = "bad version"; return false; }
  std::unique_ptr<Link> link = MakeLink(station);
  progress(0);
  if (!link->Connect(error)) return false;
  const bool ok = RunUpdate(*link, image, version, progress, error);
  link->Disconnect();
  return ok;
}

#ifndef _WIN32

bool BluetoothAvailable() {
  Bus bus;
  Objects objects;
  std::string error;
  return bus && ManagedObjects(bus, &objects, &error) && !PoweredAdapter(objects).empty();
}

std::vector<BleStation> ScanBleStations() {
  std::lock_guard l(g_scanMutex);
  std::string error;
  if (!g_scanBus) {
    auto bus = std::make_unique<Bus>();
    Objects objects;
    if (!*bus || !ManagedObjects(*bus, &objects, &error)) return {};
    const std::string adapter = PoweredAdapter(objects);
    if (adapter.empty()) return {};
    if (void* r = bus->Call(adapter, "org.bluez.Adapter1", "SetDiscoveryFilter",
                            [](DIter* it) { AppendOptions(it, {{"Transport", "le"}}); }, 5000, &error))
      D().message_unref(r);
    if (void* r = bus->Call(adapter, "org.bluez.Adapter1", "StartDiscovery", nullptr, 5000, &error)) D().message_unref(r);
    g_scanBus = std::move(bus);
  }
  Objects objects;
  if (!ManagedObjects(*g_scanBus, &objects, &error)) {
    g_scanBus.reset();
    return {};
  }
  std::vector<BleStation> out;
  for (const auto& [path, ifaces] : objects) {
    const auto d = ifaces.find("org.bluez.Device1");
    if (d == ifaces.end()) continue;
    const auto name = d->second.find("Name");
    const auto rssi = d->second.find("RSSI");   // only while it's heard (a remembered device has none)
    if (name == d->second.end() || name->second.s.rfind(kNamePrefix, 0) != 0 || rssi == d->second.end()) continue;
    out.push_back({path, name->second.s, int(rssi->second.i)});
  }
  std::sort(out.begin(), out.end(), [](const BleStation& a, const BleStation& b) { return a.name < b.name; });
  return out;
}

void StopBleScan() {
  std::lock_guard l(g_scanMutex);
  g_scanBus.reset();   // its discovery ends with it
}

#else

bool BluetoothAvailable() {
  InitThread();
  Ptr<IBluetoothAdapterStatics> statics;
  if (!Factory(L"Windows.Devices.Bluetooth.BluetoothAdapter", &statics)) return false;
  IAsyncOperation<BluetoothAdapter*>* op = nullptr;
  statics->GetDefaultAsync(&op);
  Ptr<IBluetoothAdapter> adapter;
  boolean le = false;
  if (!Await(op, adapter.Put(), 5000) || !adapter || FAILED(adapter->get_IsLowEnergySupported(&le)) || !le) return false;
  IAsyncOperation<ABI::Windows::Devices::Radios::Radio*>* rop = nullptr;
  adapter->GetRadioAsync(&rop);
  Ptr<ABI::Windows::Devices::Radios::IRadio> radio;
  ABI::Windows::Devices::Radios::RadioState state = ABI::Windows::Devices::Radios::RadioState_Unknown;
  // MinGW declares get_State with one * too many; it writes the enum all the same
  if (Await(rop, radio.Put(), 5000) && radio && SUCCEEDED(radio->get_State(reinterpret_cast<decltype(&state)*>(&state))))
    return state == ABI::Windows::Devices::Radios::RadioState_On;
  return true;   // no radio to ask: assume it's on
}

std::vector<BleStation> ScanBleStations() {
  InitThread();
  {
    std::lock_guard l(g_scanMutex);
    if (!g_watcher) {
      Ptr<IInspectable> instance;
      HStr cls(L"Windows.Devices.Bluetooth.Advertisement.BluetoothLEAdvertisementWatcher");
      if (FAILED(RoActivateInstance(cls.h, instance.Put())) || !instance.As(&g_watcher)) {
        g_watcher.Reset();
        return {};
      }
      g_watcher->put_ScanningMode(BluetoothLEScanningMode_Active);
      auto* handler = new Received();
      g_watcher->add_Received(handler, &g_token);
      handler->Release();
      g_watcher->Start();
    }
  }
  const auto now = std::chrono::steady_clock::now();
  std::vector<BleStation> out;
  std::lock_guard l(g_heardMutex);
  for (const auto& [address, heard] : g_heard) {
    if (heard.name.rfind(kNamePrefix, 0) != 0 || now - heard.at > std::chrono::seconds(10)) continue;
    char id[17];
    std::snprintf(id, sizeof id, "%012llX", static_cast<unsigned long long>(address));
    out.push_back({id, heard.name, heard.rssi});
  }
  std::sort(out.begin(), out.end(), [](const BleStation& a, const BleStation& b) { return a.name < b.name; });
  return out;
}

void StopBleScan() {
  std::lock_guard l(g_scanMutex);
  if (!g_watcher) return;
  g_watcher->Stop();
  g_watcher->remove_Received(g_token);
  g_watcher.Reset();
}

#endif

}  // namespace openhouse::installer
