package dev.nativeapi;

import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattDescriptor;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothStatusCodes;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanRecord;
import android.bluetooth.le.ScanResult;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.Build;
import android.os.ParcelUuid;

import java.util.ArrayList;
import java.util.List;
import java.util.UUID;

/**
 * Zero-third-party-dependency Android BLE bridge loaded via ApplicationContext ClassLoader.
 *
 * <p>Provides concrete subclasses of abstract Android BLE callback classes
 * ({@link ScanCallback}, {@link BluetoothGattCallback}, {@link BroadcastReceiver})
 * and API 33+ compatibility wrappers for GATT read/write/descriptor methods.
 */
@SuppressWarnings({"deprecation", "MissingPermission"})
public final class NativeApiBleHelper {
  private static final UUID CCCD_UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");

  private static volatile BroadcastReceiver adapterStateReceiver;

  private NativeApiBleHelper() {}

  // Native callbacks registered via JNI RegisterNatives from bluetooth_le_android.cpp.
  private static native void nativeOnAdapterStateChanged(int androidState);

  private static native void nativeOnScanResult(
      String address, String name, int rssi, String[] serviceUuids);

  private static native void nativeOnScanFailed(int errorCode);

  private static native void nativeOnConnectionStateChange(
      long nativeToken, int status, int newState);

  private static native void nativeOnMtuChanged(long nativeToken, int mtu, int status);

  private static native void nativeOnServicesDiscovered(
      long nativeToken, int status, String[] serviceUuids);

  private static native void nativeOnCharacteristicRead(
      long nativeToken, String serviceUuid, String charUuid, byte[] value, int status);

  private static native void nativeOnCharacteristicWrite(
      long nativeToken, String serviceUuid, String charUuid, int status);

  private static native void nativeOnDescriptorWrite(
      long nativeToken, String serviceUuid, String charUuid, String descriptorUuid, int status);

  private static native void nativeOnCharacteristicChanged(
      long nativeToken, String serviceUuid, String charUuid, byte[] value);

  public static synchronized boolean registerAdapterStateReceiver(Context context) {
    if (context == null) {
      return false;
    }
    if (adapterStateReceiver != null) {
      return true;
    }
    final Context appContext =
        context.getApplicationContext() != null ? context.getApplicationContext() : context;
    final BroadcastReceiver receiver =
        new BroadcastReceiver() {
          @Override
          public void onReceive(Context ctx, Intent intent) {
            if (intent == null || !BluetoothAdapter.ACTION_STATE_CHANGED.equals(intent.getAction())) {
              return;
            }
            final int state =
                intent.getIntExtra(BluetoothAdapter.EXTRA_STATE, BluetoothAdapter.ERROR);
            nativeOnAdapterStateChanged(state);
          }
        };
    final IntentFilter filter = new IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED);
    try {
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
        appContext.registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED);
      } else {
        appContext.registerReceiver(receiver, filter);
      }
      adapterStateReceiver = receiver;
      return true;
    } catch (RuntimeException e) {
      return false;
    }
  }

  public static synchronized void unregisterAdapterStateReceiver(Context context) {
    if (context == null || adapterStateReceiver == null) {
      return;
    }
    final Context appContext =
        context.getApplicationContext() != null ? context.getApplicationContext() : context;
    try {
      appContext.unregisterReceiver(adapterStateReceiver);
    } catch (RuntimeException ignored) {
      // Receiver may already be unregistered.
    } finally {
      adapterStateReceiver = null;
    }
  }

  public static ScanCallback createScanCallback() {
    return new ScanCallback() {
      @Override
      public void onScanResult(int callbackType, ScanResult result) {
        dispatchScanResult(result);
      }

      @Override
      public void onBatchScanResults(List<ScanResult> results) {
        if (results == null) {
          return;
        }
        for (ScanResult result : results) {
          dispatchScanResult(result);
        }
      }

      @Override
      public void onScanFailed(int errorCode) {
        nativeOnScanFailed(errorCode);
      }
    };
  }

  private static void dispatchScanResult(ScanResult result) {
    if (result == null) {
      return;
    }
    final BluetoothDevice device = result.getDevice();
    if (device == null) {
      return;
    }
    final String address = device.getAddress();
    if (address == null || address.isEmpty()) {
      return;
    }
    String name = null;
    final ScanRecord record = result.getScanRecord();
    if (record != null) {
      name = record.getDeviceName();
    }
    if (name == null || name.isEmpty()) {
      try {
        name = device.getName();
      } catch (SecurityException ignored) {
        name = "";
      }
    }
    if (name == null) {
      name = "";
    }

    final ArrayList<String> uuids = new ArrayList<>();
    if (record != null) {
      final List<ParcelUuid> parcelUuids = record.getServiceUuids();
      if (parcelUuids != null) {
        for (ParcelUuid pu : parcelUuids) {
          if (pu != null && pu.getUuid() != null) {
            uuids.add(pu.getUuid().toString());
          }
        }
      }
    }
    nativeOnScanResult(address, name, result.getRssi(), uuids.toArray(new String[0]));
  }

  public static BluetoothGattCallback createGattCallback(final long nativeToken) {
    return new BluetoothGattCallback() {
      @Override
      public void onConnectionStateChange(BluetoothGatt gatt, int status, int newState) {
        nativeOnConnectionStateChange(nativeToken, status, newState);
      }

      @Override
      public void onMtuChanged(BluetoothGatt gatt, int mtu, int status) {
        nativeOnMtuChanged(nativeToken, mtu, status);
      }

      @Override
      public void onServicesDiscovered(BluetoothGatt gatt, int status) {
        final ArrayList<String> uuids = new ArrayList<>();
        if (gatt != null && status == BluetoothGatt.GATT_SUCCESS) {
          final List<BluetoothGattService> services = gatt.getServices();
          if (services != null) {
            for (BluetoothGattService svc : services) {
              if (svc != null && svc.getUuid() != null) {
                uuids.add(svc.getUuid().toString());
              }
            }
          }
        }
        nativeOnServicesDiscovered(nativeToken, status, uuids.toArray(new String[0]));
      }

      @Override
      public void onCharacteristicRead(
          BluetoothGatt gatt, BluetoothGattCharacteristic characteristic, byte[] value, int status) {
        final String svcUuid = serviceUuidOf(characteristic);
        final String chUuid = charUuidOf(characteristic);
        nativeOnCharacteristicRead(
            nativeToken, svcUuid, chUuid, value != null ? value : new byte[0], status);
      }

      @Override
      public void onCharacteristicRead(
          BluetoothGatt gatt, BluetoothGattCharacteristic characteristic, int status) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
          return;
        }
        final String svcUuid = serviceUuidOf(characteristic);
        final String chUuid = charUuidOf(characteristic);
        final byte[] value = characteristic != null ? characteristic.getValue() : null;
        nativeOnCharacteristicRead(
            nativeToken, svcUuid, chUuid, value != null ? value : new byte[0], status);
      }

      @Override
      public void onCharacteristicWrite(
          BluetoothGatt gatt, BluetoothGattCharacteristic characteristic, int status) {
        nativeOnCharacteristicWrite(
            nativeToken, serviceUuidOf(characteristic), charUuidOf(characteristic), status);
      }

      @Override
      public void onDescriptorWrite(
          BluetoothGatt gatt, BluetoothGattDescriptor descriptor, int status) {
        final BluetoothGattCharacteristic ch =
            descriptor != null ? descriptor.getCharacteristic() : null;
        final String descUuid =
            (descriptor != null && descriptor.getUuid() != null)
                ? descriptor.getUuid().toString()
                : "";
        nativeOnDescriptorWrite(nativeToken, serviceUuidOf(ch), charUuidOf(ch), descUuid, status);
      }

      @Override
      public void onCharacteristicChanged(
          BluetoothGatt gatt, BluetoothGattCharacteristic characteristic, byte[] value) {
        nativeOnCharacteristicChanged(
            nativeToken,
            serviceUuidOf(characteristic),
            charUuidOf(characteristic),
            value != null ? value : new byte[0]);
      }

      @Override
      public void onCharacteristicChanged(
          BluetoothGatt gatt, BluetoothGattCharacteristic characteristic) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
          return;
        }
        final byte[] value = characteristic != null ? characteristic.getValue() : null;
        nativeOnCharacteristicChanged(
            nativeToken,
            serviceUuidOf(characteristic),
            charUuidOf(characteristic),
            value != null ? value : new byte[0]);
      }
    };
  }

  public static String[] getServiceCharacteristicUuids(BluetoothGatt gatt, String serviceUuid) {
    if (gatt == null || serviceUuid == null || serviceUuid.isEmpty()) {
      return null;
    }
    try {
      final BluetoothGattService service = gatt.getService(UUID.fromString(serviceUuid));
      if (service == null) {
        return null;
      }
      final List<BluetoothGattCharacteristic> chars = service.getCharacteristics();
      if (chars == null) {
        return new String[0];
      }
      final ArrayList<String> out = new ArrayList<>(chars.size());
      for (BluetoothGattCharacteristic ch : chars) {
        if (ch != null && ch.getUuid() != null) {
          out.add(ch.getUuid().toString());
        }
      }
      return out.toArray(new String[0]);
    } catch (RuntimeException e) {
      return null;
    }
  }

  public static boolean readCharacteristicCompat(
      BluetoothGatt gatt, String serviceUuid, String charUuid) {
    final BluetoothGattCharacteristic ch = findCharacteristic(gatt, serviceUuid, charUuid);
    if (ch == null) {
      return false;
    }
    try {
      return gatt.readCharacteristic(ch);
    } catch (RuntimeException e) {
      return false;
    }
  }

  public static boolean writeCharacteristicCompat(
      BluetoothGatt gatt,
      String serviceUuid,
      String charUuid,
      byte[] value,
      boolean withResponse) {
    final BluetoothGattCharacteristic ch = findCharacteristic(gatt, serviceUuid, charUuid);
    if (ch == null) {
      return false;
    }
    final byte[] payload = value != null ? value : new byte[0];
    final int writeType =
        withResponse
            ? BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
            : BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE;
    try {
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
        return gatt.writeCharacteristic(ch, payload, writeType) == BluetoothStatusCodes.SUCCESS;
      }
      ch.setWriteType(writeType);
      ch.setValue(payload);
      return gatt.writeCharacteristic(ch);
    } catch (RuntimeException e) {
      return false;
    }
  }

  /**
   * Configures local characteristic notification and writes CCCD (0x2902) when present.
   *
   * @return 1 if an asynchronous CCCD descriptor write was initiated (wait for
   *     onDescriptorWrite), 2 if local notification was toggled and no CCCD descriptor
   *     exists (complete immediately), or 0 on failure.
   */
  public static int setCharacteristicNotificationCompat(
      BluetoothGatt gatt, String serviceUuid, String charUuid, boolean enabled) {
    final BluetoothGattCharacteristic ch = findCharacteristic(gatt, serviceUuid, charUuid);
    if (ch == null) {
      return 0;
    }
    try {
      if (!gatt.setCharacteristicNotification(ch, enabled)) {
        return 0;
      }
      final BluetoothGattDescriptor cccd = ch.getDescriptor(CCCD_UUID);
      if (cccd == null) {
        return 2;
      }
      final int props = ch.getProperties();
      final byte[] value;
      if (!enabled) {
        value = BluetoothGattDescriptor.DISABLE_NOTIFICATION_VALUE;
      } else if ((props & BluetoothGattCharacteristic.PROPERTY_NOTIFY) != 0) {
        value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE;
      } else if ((props & BluetoothGattCharacteristic.PROPERTY_INDICATE) != 0) {
        value = BluetoothGattDescriptor.ENABLE_INDICATION_VALUE;
      } else {
        value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE;
      }
      final boolean ok;
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
        ok = gatt.writeDescriptor(cccd, value) == BluetoothStatusCodes.SUCCESS;
      } else {
        cccd.setValue(value);
        ok = gatt.writeDescriptor(cccd);
      }
      return ok ? 1 : 0;
    } catch (RuntimeException e) {
      return 0;
    }
  }

  private static BluetoothGattCharacteristic findCharacteristic(
      BluetoothGatt gatt, String serviceUuid, String charUuid) {
    if (gatt == null || serviceUuid == null || charUuid == null) {
      return null;
    }
    try {
      final BluetoothGattService service = gatt.getService(UUID.fromString(serviceUuid));
      if (service == null) {
        return null;
      }
      return service.getCharacteristic(UUID.fromString(charUuid));
    } catch (RuntimeException e) {
      return null;
    }
  }

  private static String serviceUuidOf(BluetoothGattCharacteristic ch) {
    if (ch == null || ch.getService() == null || ch.getService().getUuid() == null) {
      return "";
    }
    return ch.getService().getUuid().toString();
  }

  private static String charUuidOf(BluetoothGattCharacteristic ch) {
    if (ch == null || ch.getUuid() == null) {
      return "";
    }
    return ch.getUuid().toString();
  }
}
