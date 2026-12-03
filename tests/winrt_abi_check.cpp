// Checks src/common/winrt_gatt.hpp's own WinRT declarations against MinGW's windows.devices.*.h (only built where
// those exist, MinGW 12 or newer): every method's vtable slot, every IID and the enum values used.
// Run it (Wine is enough): it prints each mismatch and exits 1 on any.
#include <cstdio>
#include <cstdint>
#include <cstring>

#include <windows.h>
// MinGW defines IReference<unsigned char> twice (GATT's BYTE, foundation's boolean): the GATT one is skipped
#define ____FIReference_1_BYTE_INTERFACE_DEFINED__
#include <windows.foundation.h>
#include <windows.devices.bluetooth.h>
#include <windows.devices.bluetooth.advertisement.h>
#include <windows.devices.bluetooth.genericattributeprofile.h>
#include <windows.devices.radios.h>
#include <windows.security.cryptography.h>

#include "common/winrt_gatt.hpp"

namespace {

int g_bad = 0;

// A virtual member function pointer's vtable slot (Itanium C++ ABI, which MinGW's g++ uses: 1 + byte offset).
template <class C, class F>
long Slot(F C::*f) {
  static_assert(sizeof(f) == 2 * sizeof(void*));
  uintptr_t raw[2];
  std::memcpy(raw, &f, sizeof raw);
  return (raw[0] & 1) ? long((raw[0] - 1) / sizeof(void*)) : -1;
}

void Same(const char* what, long mine, long theirs) {
  if (mine != theirs || mine < 0) {
    std::printf("MISMATCH %s: ours %ld, MinGW's %ld\n", what, mine, theirs);
    ++g_bad;
  }
}

void SameIid(const char* what, const GUID& mine, const GUID& theirs) {
  if (!IsEqualGUID(mine, theirs)) {
    std::printf("MISMATCH %s IID\n", what);
    ++g_bad;
  }
}

}  // namespace

namespace W = ABI::Windows::Foundation;
namespace B = ABI::Windows::Devices::Bluetooth;
namespace A = ABI::Windows::Devices::Bluetooth::Advertisement;
namespace G = ABI::Windows::Devices::Bluetooth::GenericAttributeProfile;
namespace R = ABI::Windows::Devices::Radios;
namespace C = ABI::Windows::Security::Cryptography;
namespace O = lh::winrt::abi;

#define SLOT(Mine, Theirs, Method) Same(#Mine "::" #Method, Slot(&O::Mine::Method), Slot(&Theirs::Method))
#define IID_OF(Mine, Theirs) SameIid(#Mine, O::Mine::iid, __uuidof(Theirs))
#define VALUE(what, mine, theirs) Same(what, long(mine), long(theirs))

int main() {
  // Windows.Foundation
  IID_OF(IAsyncInfo, ::IAsyncInfo);
  SLOT(IAsyncInfo, ::IAsyncInfo, get_Id);
  SLOT(IAsyncInfo, ::IAsyncInfo, get_Status);
  SLOT(IAsyncInfo, ::IAsyncInfo, get_ErrorCode);
  SLOT(IAsyncInfo, ::IAsyncInfo, Cancel);
  using OpDevice = W::IAsyncOperation<B::BluetoothLEDevice*>;
  SLOT(IAsyncOperation, OpDevice, put_Completed);
  SLOT(IAsyncOperation, OpDevice, get_Completed);
  SLOT(IAsyncOperation, OpDevice, GetResults);
  using View = W::Collections::IVectorView<G::GattCharacteristic*>;
  SLOT(IVectorView, View, GetAt);
  SLOT(IVectorView, View, get_Size);
  SLOT(IReferenceByte, W::IReference<BYTE>, get_Value);
  IID_OF(IClosable, W::IClosable);
  SLOT(IClosable, W::IClosable, Close);
  IID_OF(IAgile, ::IAgileObject);

  // Windows.Devices.Bluetooth
  IID_OF(IBluetoothLEDeviceStatics, B::IBluetoothLEDeviceStatics);
  SLOT(IBluetoothLEDeviceStatics, B::IBluetoothLEDeviceStatics, FromIdAsync);
  SLOT(IBluetoothLEDeviceStatics, B::IBluetoothLEDeviceStatics, FromBluetoothAddressAsync);
  IID_OF(IBluetoothLEDevice, B::IBluetoothLEDevice);
  SLOT(IBluetoothLEDevice, B::IBluetoothLEDevice, get_DeviceId);
  SLOT(IBluetoothLEDevice, B::IBluetoothLEDevice, get_Name);
  SLOT(IBluetoothLEDevice, B::IBluetoothLEDevice, get_GattServices);
  SLOT(IBluetoothLEDevice, B::IBluetoothLEDevice, get_ConnectionStatus);
  SLOT(IBluetoothLEDevice, B::IBluetoothLEDevice, get_BluetoothAddress);
  SLOT(IBluetoothLEDevice, B::IBluetoothLEDevice, GetGattService);
  IID_OF(IBluetoothAdapterStatics, B::IBluetoothAdapterStatics);
  SLOT(IBluetoothAdapterStatics, B::IBluetoothAdapterStatics, GetDeviceSelector);
  SLOT(IBluetoothAdapterStatics, B::IBluetoothAdapterStatics, FromIdAsync);
  SLOT(IBluetoothAdapterStatics, B::IBluetoothAdapterStatics, GetDefaultAsync);
  IID_OF(IBluetoothAdapter, B::IBluetoothAdapter);
  SLOT(IBluetoothAdapter, B::IBluetoothAdapter, get_DeviceId);
  SLOT(IBluetoothAdapter, B::IBluetoothAdapter, get_BluetoothAddress);
  SLOT(IBluetoothAdapter, B::IBluetoothAdapter, get_IsClassicSupported);
  SLOT(IBluetoothAdapter, B::IBluetoothAdapter, get_IsLowEnergySupported);
  SLOT(IBluetoothAdapter, B::IBluetoothAdapter, get_IsPeripheralRoleSupported);
  SLOT(IBluetoothAdapter, B::IBluetoothAdapter, get_IsCentralRoleSupported);
  SLOT(IBluetoothAdapter, B::IBluetoothAdapter, get_IsAdvertisementOffloadSupported);
  SLOT(IBluetoothAdapter, B::IBluetoothAdapter, GetRadioAsync);
  // IBluetoothLEDevice3 isn't in MinGW's headers (only declared): its IID and slots can't be checked here.

  // Windows.Devices.Radios
  IID_OF(IRadio, R::IRadio);
  SLOT(IRadio, R::IRadio, SetStateAsync);
  SLOT(IRadio, R::IRadio, add_StateChanged);
  SLOT(IRadio, R::IRadio, remove_StateChanged);
  SLOT(IRadio, R::IRadio, get_State);
  VALUE("RadioState On", O::RadioOn, R::RadioState_On);
  VALUE("RadioState Unknown", O::RadioUnknown, R::RadioState_Unknown);

  // Windows.Devices.Bluetooth.GenericAttributeProfile
  IID_OF(IGattDeviceService, G::IGattDeviceService);
  IID_OF(IGattDeviceService3, G::IGattDeviceService3);
  SLOT(IGattDeviceService3, G::IGattDeviceService3, get_DeviceAccessInformation);
  SLOT(IGattDeviceService3, G::IGattDeviceService3, get_Session);
  SLOT(IGattDeviceService3, G::IGattDeviceService3, get_SharingMode);
  SLOT(IGattDeviceService3, G::IGattDeviceService3, RequestAccessAsync);
  SLOT(IGattDeviceService3, G::IGattDeviceService3, OpenAsync);
  SLOT(IGattDeviceService3, G::IGattDeviceService3, GetCharacteristicsAsync);
  SLOT(IGattDeviceService3, G::IGattDeviceService3, GetCharacteristicsWithCacheModeAsync);
  SLOT(IGattDeviceService3, G::IGattDeviceService3, GetCharacteristicsForUuidAsync);
  SLOT(IGattDeviceService3, G::IGattDeviceService3, GetCharacteristicsForUuidWithCacheModeAsync);
  IID_OF(IGattCharacteristicsResult, G::IGattCharacteristicsResult);
  SLOT(IGattCharacteristicsResult, G::IGattCharacteristicsResult, get_Status);
  SLOT(IGattCharacteristicsResult, G::IGattCharacteristicsResult, get_ProtocolError);
  SLOT(IGattCharacteristicsResult, G::IGattCharacteristicsResult, get_Characteristics);
  IID_OF(IGattCharacteristic, G::IGattCharacteristic);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, GetDescriptors);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, get_CharacteristicProperties);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, get_ProtectionLevel);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, put_ProtectionLevel);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, get_UserDescription);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, get_Uuid);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, get_AttributeHandle);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, get_PresentationFormats);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, ReadValueAsync);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, ReadValueWithCacheModeAsync);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, WriteValueAsync);
  SLOT(IGattCharacteristic, G::IGattCharacteristic, WriteValueWithOptionAsync);
  IID_OF(IGattCharacteristic3, G::IGattCharacteristic3);
  SLOT(IGattCharacteristic3, G::IGattCharacteristic3, GetDescriptorsAsync);
  SLOT(IGattCharacteristic3, G::IGattCharacteristic3, GetDescriptorsWithCacheModeAsync);
  SLOT(IGattCharacteristic3, G::IGattCharacteristic3, GetDescriptorsForUuidAsync);
  SLOT(IGattCharacteristic3, G::IGattCharacteristic3, GetDescriptorsForUuidWithCacheModeAsync);
  SLOT(IGattCharacteristic3, G::IGattCharacteristic3, WriteValueWithResultAsync);
  SLOT(IGattCharacteristic3, G::IGattCharacteristic3, WriteValueWithResultAndOptionAsync);
  IID_OF(IGattReadResult, G::IGattReadResult);
  SLOT(IGattReadResult, G::IGattReadResult, get_Status);
  SLOT(IGattReadResult, G::IGattReadResult, get_Value);
  IID_OF(IGattWriteResult, G::IGattWriteResult);
  SLOT(IGattWriteResult, G::IGattWriteResult, get_Status);
  SLOT(IGattWriteResult, G::IGattWriteResult, get_ProtocolError);
  VALUE("GattCommunicationStatus Success", O::GattSuccess, G::GattCommunicationStatus_Success);
  VALUE("GattCommunicationStatus Unreachable", O::GattUnreachable, G::GattCommunicationStatus_Unreachable);
  VALUE("GattCommunicationStatus ProtocolError", O::GattProtocolError, G::GattCommunicationStatus_ProtocolError);
  VALUE("GattCommunicationStatus AccessDenied", O::GattAccessDenied, G::GattCommunicationStatus_AccessDenied);
  VALUE("GattWriteOption WithResponse", O::WriteWithResponse, G::GattWriteOption_WriteWithResponse);
  VALUE("GattWriteOption WithoutResponse", O::WriteWithoutResponse, G::GattWriteOption_WriteWithoutResponse);
  VALUE("BluetoothCacheMode Cached", O::Cached, B::BluetoothCacheMode_Cached);
  VALUE("BluetoothCacheMode Uncached", O::Uncached, B::BluetoothCacheMode_Uncached);

  // Windows.Devices.Bluetooth.Advertisement
  IID_OF(IBluetoothLEAdvertisement, A::IBluetoothLEAdvertisement);
  SLOT(IBluetoothLEAdvertisement, A::IBluetoothLEAdvertisement, get_Flags);
  SLOT(IBluetoothLEAdvertisement, A::IBluetoothLEAdvertisement, put_Flags);
  SLOT(IBluetoothLEAdvertisement, A::IBluetoothLEAdvertisement, get_LocalName);
  IID_OF(IBluetoothLEAdvertisementReceivedEventArgs, A::IBluetoothLEAdvertisementReceivedEventArgs);
  SLOT(IBluetoothLEAdvertisementReceivedEventArgs, A::IBluetoothLEAdvertisementReceivedEventArgs, get_RawSignalStrengthInDBm);
  SLOT(IBluetoothLEAdvertisementReceivedEventArgs, A::IBluetoothLEAdvertisementReceivedEventArgs, get_BluetoothAddress);
  SLOT(IBluetoothLEAdvertisementReceivedEventArgs, A::IBluetoothLEAdvertisementReceivedEventArgs, get_AdvertisementType);
  SLOT(IBluetoothLEAdvertisementReceivedEventArgs, A::IBluetoothLEAdvertisementReceivedEventArgs, get_Timestamp);
  SLOT(IBluetoothLEAdvertisementReceivedEventArgs, A::IBluetoothLEAdvertisementReceivedEventArgs, get_Advertisement);
  IID_OF(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, get_MinSamplingInterval);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, get_MaxSamplingInterval);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, get_MinOutOfRangeTimeout);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, get_MaxOutOfRangeTimeout);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, get_Status);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, get_ScanningMode);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, put_ScanningMode);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, get_SignalStrengthFilter);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, put_SignalStrengthFilter);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, get_AdvertisementFilter);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, put_AdvertisementFilter);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, Start);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, Stop);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, add_Received);
  SLOT(IBluetoothLEAdvertisementWatcher, A::IBluetoothLEAdvertisementWatcher, remove_Received);
  VALUE("BluetoothLEScanningMode Active", O::Active, A::BluetoothLEScanningMode_Active);
  using Handler = W::ITypedEventHandler<A::BluetoothLEAdvertisementWatcher*, A::BluetoothLEAdvertisementReceivedEventArgs*>;
  IID_OF(IReceivedHandler, Handler);
  SLOT(IReceivedHandler, Handler, Invoke);

  // Windows.Security.Cryptography
  IID_OF(ICryptographicBufferStatics, C::ICryptographicBufferStatics);
  SLOT(ICryptographicBufferStatics, C::ICryptographicBufferStatics, Compare);
  SLOT(ICryptographicBufferStatics, C::ICryptographicBufferStatics, GenerateRandom);
  SLOT(ICryptographicBufferStatics, C::ICryptographicBufferStatics, GenerateRandomNumber);
  SLOT(ICryptographicBufferStatics, C::ICryptographicBufferStatics, CreateFromByteArray);
  SLOT(ICryptographicBufferStatics, C::ICryptographicBufferStatics, CopyToByteArray);

  std::printf("%s: %d mismatch(es)\n", g_bad ? "FAILED" : "ok", g_bad);
  return g_bad ? 1 : 0;
}
