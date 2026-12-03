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
#include "common/winrt_gatt.hpp"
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
    if (!D().ok) { error_ = TR("libdbus-1 not found"); return; }
    DError e;
    D().error_init(&e);
    conn_ = D().bus_get_private(kSystemBus, &e);
    if (!conn_) {
      error_ = e.message ? e.message : TR("no system bus");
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
    if (!msg) { *error = TR("out of memory"); return nullptr; }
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
      *error = e.message ? e.message : TR("D-Bus call failed");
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
    if (c == chars_.end()) { *error = TR("no characteristic"); return false; }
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
    if (c == chars_.end()) { *error = TR("no characteristic"); return -1; }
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
class WinLink : public Link {
 public:
  explicit WinLink(uint64_t address) : address_(address) {}
  ~WinLink() override { Disconnect(); }

  bool Connect(std::string* error) override {
    lh::winrt::InitThread();
    if (!lh::winrt::OpenHeard(device_, address_, error)) { *error = TR("the base station wasn't found"); return false; }
    return true;
  }
  bool Read(const char* service, const char* chr, std::string* out, std::string* error) override {
    if (device_.Read(service, chr, lh::winrt::kUncached, out, error)) return true;
    *error = TR("couldn't read from the base station");
    return false;
  }
  int Write(const char* service, const char* chr, const std::string& data, std::string* error) override {
    const int r = device_.Write(service, chr, lh::winrt::kUncached, data, true, error);
    if (r < 0) *error = TR("lost the connection to the base station");
    return r;
  }
  void Disconnect() override { device_.Close(); }

 private:
  uint64_t address_;
  lh::winrt::Device device_;
};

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
  if (version.size() != 3) { *error = TR("bad version"); return false; }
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

bool BluetoothAvailable() { return lh::winrt::AdapterOn(); }

std::vector<BleStation> ScanBleStations() {
  lh::winrt::Scanner::Get().Start();
  const auto now = std::chrono::steady_clock::now();
  std::vector<BleStation> out;
  for (const auto& [address, heard] : lh::winrt::Scanner::Get().Snapshot()) {
    if (heard.name.rfind(kNamePrefix, 0) != 0 || now - heard.at > std::chrono::seconds(10)) continue;
    char id[17];
    std::snprintf(id, sizeof id, "%012llX", static_cast<unsigned long long>(address));
    out.push_back({id, heard.name, heard.rssi});
  }
  std::sort(out.begin(), out.end(), [](const BleStation& a, const BleStation& b) { return a.name < b.name; });
  return out;
}

void StopBleScan() { lh::winrt::Scanner::Get().Stop(); }

#endif

}  // namespace openhouse::installer
