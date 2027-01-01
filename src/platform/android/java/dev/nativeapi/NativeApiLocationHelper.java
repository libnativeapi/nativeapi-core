package dev.nativeapi;

import android.Manifest;
import android.content.Context;
import android.content.pm.PackageManager;
import android.location.Address;
import android.location.Geocoder;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.os.Build;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.function.Consumer;

/**
 * Zero-GMS pure AOSP location and geocoding helper for nativeapi.
 *
 * <p>Loaded dynamically from JNI via {@code ApplicationContext.getClassLoader().loadClass} so
 * background native threads never fail lookup under the boot ClassLoader. Uses pure AOSP
 * {@link LocationManager} ({@code FUSED_PROVIDER} on API 31+ / {@code GPS_PROVIDER} +
 * {@code NETWORK_PROVIDER} fallback on API &lt; 31) and {@link Geocoder} (async
 * {@code GeocodeListener} on API 33+, background executor on API &lt; 33).
 */
@SuppressWarnings("deprecation")
public final class NativeApiLocationHelper {
  // Mirrors nativeapi::LocationStatus enum ordinals.
  private static final int STATUS_OK = 0;
  private static final int STATUS_CANCELLED = 1;
  private static final int STATUS_PERMISSION_DENIED = 2;
  private static final int STATUS_SERVICE_DISABLED = 3;
  private static final int STATUS_TIMEOUT = 4;
  private static final int STATUS_NETWORK_ERROR = 5;
  private static final int STATUS_FAILED = 6;
  private static final int STATUS_UNSUPPORTED = 7;

  // Mirrors nativeapi::LocationAccuracy enum ordinals.
  private static final int ACCURACY_REDUCED = 0;

  private static final int MAX_GEOCODE_RESULTS = 5;

  private static final Handler MAIN_HANDLER = new Handler(Looper.getMainLooper());
  private static final ExecutorService GEOCODE_EXECUTOR = Executors.newCachedThreadPool();
  private static final Map<Long, SingleRequestHandle> PENDING_SINGLE = new ConcurrentHashMap<>();

  private static final Object CONTINUOUS_LOCK = new Object();
  private static LocationManager sContinuousManager;
  private static LocationListener sContinuousListener;

  private NativeApiLocationHelper() {}

  private static final class SingleRequestHandle {
    final AtomicBoolean settled = new AtomicBoolean(false);
    final List<CancellationSignal> signals = new ArrayList<>();
    final List<LocationListener> listeners = new ArrayList<>();
    LocationManager manager;
    Runnable timeoutRunnable;

    void cancelNative() {
      MAIN_HANDLER.post(
          new Runnable() {
            @Override
            public void run() {
              if (timeoutRunnable != null) {
                MAIN_HANDLER.removeCallbacks(timeoutRunnable);
                timeoutRunnable = null;
              }
              for (CancellationSignal signal : signals) {
                try {
                  signal.cancel();
                } catch (RuntimeException ignored) {
                }
              }
              signals.clear();
              if (manager != null) {
                for (LocationListener listener : listeners) {
                  try {
                    manager.removeUpdates(listener);
                  } catch (RuntimeException ignored) {
                  }
                }
              }
              listeners.clear();
            }
          });
    }
  }

  private static boolean hasPermission(Context ctx, String permission) {
    if (ctx == null) {
      return false;
    }
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
      return ctx.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED;
    }
    return ctx.checkCallingOrSelfPermission(permission) == PackageManager.PERMISSION_GRANTED;
  }

  private static boolean isServiceEnabled(LocationManager lm) {
    if (lm == null) {
      return false;
    }
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
      return lm.isLocationEnabled();
    }
    boolean gps = false;
    boolean net = false;
    try {
      gps = lm.isProviderEnabled(LocationManager.GPS_PROVIDER);
    } catch (RuntimeException ignored) {
    }
    try {
      net = lm.isProviderEnabled(LocationManager.NETWORK_PROVIDER);
    } catch (RuntimeException ignored) {
    }
    return gps || net;
  }

  private static boolean isLocationMock(Location location) {
    if (location == null) {
      return false;
    }
    if (Build.VERSION.SDK_INT >= 31) {
      return location.isMock();
    }
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.JELLY_BEAN_MR2) {
      return location.isFromMockProvider();
    }
    return false;
  }

  private static void deliverLocationSuccess(long requestId, Location loc) {
    double lat = loc.getLatitude();
    double lon = loc.getLongitude();
    double alt = loc.hasAltitude() ? loc.getAltitude() : 0.0;
    double hAcc = loc.hasAccuracy() ? loc.getAccuracy() : -1.0;
    double vAcc = -1.0;
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && loc.hasVerticalAccuracy()) {
      vAcc = loc.getVerticalAccuracyMeters();
    }
    double speed = loc.hasSpeed() ? loc.getSpeed() : -1.0;
    double course = loc.hasBearing() ? loc.getBearing() : -1.0;
    long ts = loc.getTime();
    boolean mock = isLocationMock(loc);
    nativeOnSingleLocationSuccess(requestId, lat, lon, alt, hAcc, vAcc, speed, course, ts, mock);
  }

  private static void deliverContinuousUpdate(Location loc) {
    double lat = loc.getLatitude();
    double lon = loc.getLongitude();
    double alt = loc.hasAltitude() ? loc.getAltitude() : 0.0;
    double hAcc = loc.hasAccuracy() ? loc.getAccuracy() : -1.0;
    double vAcc = -1.0;
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && loc.hasVerticalAccuracy()) {
      vAcc = loc.getVerticalAccuracyMeters();
    }
    double speed = loc.hasSpeed() ? loc.getSpeed() : -1.0;
    double course = loc.hasBearing() ? loc.getBearing() : -1.0;
    long ts = loc.getTime();
    boolean mock = isLocationMock(loc);
    nativeOnLocationUpdated(lat, lon, alt, hAcc, vAcc, speed, course, ts, mock);
  }

  private static List<String> selectProviders(
      LocationManager lm, int accuracyTier, boolean hasFine, boolean hasCoarse) {
    List<String> providers = new ArrayList<>();
    if (Build.VERSION.SDK_INT >= 31) {
      try {
        if (lm.hasProvider(LocationManager.FUSED_PROVIDER)) {
          providers.add(LocationManager.FUSED_PROVIDER);
          return providers;
        }
      } catch (RuntimeException ignored) {
      }
    }
    boolean wantFine = hasFine && accuracyTier != ACCURACY_REDUCED;
    if (wantFine) {
      try {
        if (lm.isProviderEnabled(LocationManager.GPS_PROVIDER)) {
          providers.add(LocationManager.GPS_PROVIDER);
        }
      } catch (RuntimeException ignored) {
      }
    }
    if (hasCoarse || hasFine) {
      try {
        if (lm.isProviderEnabled(LocationManager.NETWORK_PROVIDER)) {
          providers.add(LocationManager.NETWORK_PROVIDER);
        }
      } catch (RuntimeException ignored) {
      }
    }
    if (providers.isEmpty() && (hasFine || hasCoarse)) {
      try {
        if (lm.isProviderEnabled(LocationManager.PASSIVE_PROVIDER)) {
          providers.add(LocationManager.PASSIVE_PROVIDER);
        }
      } catch (RuntimeException ignored) {
      }
    }
    return providers;
  }

  public static void requestSingleLocation(
      final Context context,
      final long requestId,
      final int accuracyTier,
      final long timeoutMs) {
    if (context == null) {
      nativeOnSingleLocationError(requestId, STATUS_FAILED, "Android Context is null");
      return;
    }

    final LocationManager lm =
        (LocationManager) context.getSystemService(Context.LOCATION_SERVICE);
    if (lm == null) {
      nativeOnSingleLocationError(requestId, STATUS_UNSUPPORTED, "LocationManager unavailable");
      return;
    }

    final boolean hasFine = hasPermission(context, Manifest.permission.ACCESS_FINE_LOCATION);
    final boolean hasCoarse = hasPermission(context, Manifest.permission.ACCESS_COARSE_LOCATION);
    if (!hasFine && !hasCoarse) {
      nativeOnSingleLocationError(
          requestId, STATUS_PERMISSION_DENIED, "Location permission not granted");
      return;
    }

    if (!isServiceEnabled(lm)) {
      nativeOnSingleLocationError(
          requestId, STATUS_SERVICE_DISABLED, "Location services are disabled");
      return;
    }

    final List<String> providers = selectProviders(lm, accuracyTier, hasFine, hasCoarse);
    if (providers.isEmpty()) {
      nativeOnSingleLocationError(
          requestId, STATUS_SERVICE_DISABLED, "No enabled location providers available");
      return;
    }

    final SingleRequestHandle handle = new SingleRequestHandle();
    handle.manager = lm;
    PENDING_SINGLE.put(requestId, handle);

    MAIN_HANDLER.post(
        new Runnable() {
          @Override
          public void run() {
            if (handle.settled.get()) {
              return;
            }
            handle.timeoutRunnable =
                new Runnable() {
                  @Override
                  public void run() {
                    if (handle.settled.compareAndSet(false, true)) {
                      PENDING_SINGLE.remove(requestId);
                      handle.cancelNative();
                      nativeOnSingleLocationError(
                          requestId, STATUS_TIMEOUT, "Single location request timed out");
                    }
                  }
                };
            MAIN_HANDLER.postDelayed(handle.timeoutRunnable, Math.max(100L, timeoutMs));

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
              for (String provider : providers) {
                final CancellationSignal signal = new CancellationSignal();
                handle.signals.add(signal);
                try {
                  lm.getCurrentLocation(
                      provider,
                      signal,
                      context.getMainExecutor(),
                      new Consumer<Location>() {
                        @Override
                        public void accept(Location loc) {
                          if (loc == null) {
                            return;
                          }
                          if (handle.settled.compareAndSet(false, true)) {
                            PENDING_SINGLE.remove(requestId);
                            handle.cancelNative();
                            deliverLocationSuccess(requestId, loc);
                          }
                        }
                      });
                } catch (SecurityException se) {
                  if (handle.settled.compareAndSet(false, true)) {
                    PENDING_SINGLE.remove(requestId);
                    handle.cancelNative();
                    nativeOnSingleLocationError(
                        requestId, STATUS_PERMISSION_DENIED, se.getMessage());
                  }
                  return;
                } catch (RuntimeException re) {
                  if (providers.size() == 1 && handle.settled.compareAndSet(false, true)) {
                    PENDING_SINGLE.remove(requestId);
                    handle.cancelNative();
                    nativeOnSingleLocationError(requestId, STATUS_FAILED, re.getMessage());
                    return;
                  }
                }
              }
            } else {
              for (String provider : providers) {
                final LocationListener listener =
                    new LocationListener() {
                      @Override
                      public void onLocationChanged(Location loc) {
                        if (loc == null) {
                          return;
                        }
                        if (handle.settled.compareAndSet(false, true)) {
                          PENDING_SINGLE.remove(requestId);
                          handle.cancelNative();
                          deliverLocationSuccess(requestId, loc);
                        }
                      }

                      @Override
                      public void onStatusChanged(String p, int status, Bundle extras) {}

                      @Override
                      public void onProviderEnabled(String p) {}

                      @Override
                      public void onProviderDisabled(String p) {}
                    };
                handle.listeners.add(listener);
                try {
                  lm.requestLocationUpdates(provider, 0L, 0.0f, listener, Looper.getMainLooper());
                } catch (SecurityException se) {
                  if (handle.settled.compareAndSet(false, true)) {
                    PENDING_SINGLE.remove(requestId);
                    handle.cancelNative();
                    nativeOnSingleLocationError(
                        requestId, STATUS_PERMISSION_DENIED, se.getMessage());
                  }
                  return;
                } catch (RuntimeException re) {
                  if (providers.size() == 1 && handle.settled.compareAndSet(false, true)) {
                    PENDING_SINGLE.remove(requestId);
                    handle.cancelNative();
                    nativeOnSingleLocationError(requestId, STATUS_FAILED, re.getMessage());
                    return;
                  }
                }
              }
            }
          }
        });
  }

  public static void cancelSingleLocation(long requestId) {
    final SingleRequestHandle handle = PENDING_SINGLE.remove(requestId);
    if (handle != null) {
      handle.settled.set(true);
      handle.cancelNative();
    }
  }

  public static boolean startUpdating(
      final Context context,
      final int accuracyTier,
      final float distanceFilterMeters,
      final long intervalMs) {
    if (context == null) {
      nativeOnLocationFailed(STATUS_FAILED, "Android Context is null");
      return false;
    }
    final LocationManager lm =
        (LocationManager) context.getSystemService(Context.LOCATION_SERVICE);
    if (lm == null) {
      nativeOnLocationFailed(STATUS_UNSUPPORTED, "LocationManager unavailable");
      return false;
    }

    final boolean hasFine = hasPermission(context, Manifest.permission.ACCESS_FINE_LOCATION);
    final boolean hasCoarse = hasPermission(context, Manifest.permission.ACCESS_COARSE_LOCATION);
    if (!hasFine && !hasCoarse) {
      nativeOnLocationFailed(STATUS_PERMISSION_DENIED, "Location permission not granted");
      return false;
    }
    if (!isServiceEnabled(lm)) {
      nativeOnLocationFailed(STATUS_SERVICE_DISABLED, "Location services are disabled");
      return false;
    }

    final List<String> providers = selectProviders(lm, accuracyTier, hasFine, hasCoarse);
    if (providers.isEmpty()) {
      nativeOnLocationFailed(STATUS_SERVICE_DISABLED, "No enabled location providers available");
      return false;
    }

    stopUpdating();

    final LocationListener listener =
        new LocationListener() {
          @Override
          public void onLocationChanged(Location loc) {
            if (loc != null) {
              deliverContinuousUpdate(loc);
            }
          }

          @Override
          public void onStatusChanged(String provider, int status, Bundle extras) {}

          @Override
          public void onProviderEnabled(String provider) {}

          @Override
          public void onProviderDisabled(String provider) {
            if (!isServiceEnabled(lm)) {
              nativeOnLocationFailed(STATUS_SERVICE_DISABLED, "Location provider disabled");
            }
          }
        };

    synchronized (CONTINUOUS_LOCK) {
      sContinuousManager = lm;
      sContinuousListener = listener;
    }

    MAIN_HANDLER.post(
        new Runnable() {
          @Override
          public void run() {
            synchronized (CONTINUOUS_LOCK) {
              if (sContinuousListener != listener) {
                return;
              }
            }
            final long minTime = Math.max(0L, intervalMs);
            final float minDist = Math.max(0.0f, distanceFilterMeters);
            for (String provider : providers) {
              try {
                lm.requestLocationUpdates(
                    provider, minTime, minDist, listener, Looper.getMainLooper());
              } catch (SecurityException se) {
                nativeOnLocationFailed(STATUS_PERMISSION_DENIED, se.getMessage());
                stopUpdating();
                return;
              } catch (RuntimeException re) {
                if (providers.size() == 1) {
                  nativeOnLocationFailed(STATUS_FAILED, re.getMessage());
                  stopUpdating();
                  return;
                }
              }
            }
          }
        });

    return true;
  }

  public static void stopUpdating() {
    final LocationManager lm;
    final LocationListener listener;
    synchronized (CONTINUOUS_LOCK) {
      lm = sContinuousManager;
      listener = sContinuousListener;
      sContinuousManager = null;
      sContinuousListener = null;
    }
    if (lm != null && listener != null) {
      MAIN_HANDLER.post(
          new Runnable() {
            @Override
            public void run() {
              try {
                lm.removeUpdates(listener);
              } catch (RuntimeException ignored) {
              }
            }
          });
    }
  }

  private static Locale parseLocale(String localeTag) {
    if (localeTag == null || localeTag.isEmpty()) {
      return Locale.getDefault();
    }
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.LOLLIPOP) {
      return Locale.forLanguageTag(localeTag);
    }
    return new Locale(localeTag);
  }

  private static String safeStr(String s) {
    return s != null ? s : "";
  }

  private static String[] flattenAddresses(List<Address> addresses) {
    if (addresses == null || addresses.isEmpty()) {
      return new String[0];
    }
    // 11 string fields per Address:
    // name, formattedAddress, country, countryCode, adminArea, locality,
    // subLocality, thoroughfare, postalCode, latitude, longitude
    String[] out = new String[addresses.size() * 11];
    for (int i = 0; i < addresses.size(); ++i) {
      Address a = addresses.get(i);
      int base = i * 11;
      StringBuilder formatted = new StringBuilder();
      int maxLine = a.getMaxAddressLineIndex();
      for (int line = 0; line <= maxLine; ++line) {
        String part = a.getAddressLine(line);
        if (part != null && !part.isEmpty()) {
          if (formatted.length() > 0) {
            formatted.append(", ");
          }
          formatted.append(part);
        }
      }
      String street = safeStr(a.getThoroughfare());
      String subStreet = safeStr(a.getSubThoroughfare());
      String thoroughfare = street;
      if (!street.isEmpty() && !subStreet.isEmpty()) {
        thoroughfare = street + " " + subStreet;
      } else if (street.isEmpty()) {
        thoroughfare = subStreet;
      }

      out[base] = safeStr(a.getFeatureName());
      out[base + 1] = formatted.toString();
      out[base + 2] = safeStr(a.getCountryName());
      out[base + 3] = safeStr(a.getCountryCode());
      out[base + 4] = safeStr(a.getAdminArea());
      out[base + 5] = safeStr(a.getLocality());
      out[base + 6] = safeStr(a.getSubLocality());
      out[base + 7] = thoroughfare;
      out[base + 8] = safeStr(a.getPostalCode());
      out[base + 9] = a.hasLatitude() ? Double.toString(a.getLatitude()) : "0.0";
      out[base + 10] = a.hasLongitude() ? Double.toString(a.getLongitude()) : "0.0";
    }
    return out;
  }

  public static void reverseGeocode(
      final Context context,
      final long geocodeId,
      final double latitude,
      final double longitude,
      final String localeTag) {
    if (context == null || !Geocoder.isPresent()) {
      nativeOnGeocodeError(geocodeId, STATUS_UNSUPPORTED, "Android Geocoder is not available");
      return;
    }
    final Geocoder geocoder = new Geocoder(context, parseLocale(localeTag));
    if (Build.VERSION.SDK_INT >= 33) {
      try {
        geocoder.getFromLocation(
            latitude,
            longitude,
            MAX_GEOCODE_RESULTS,
            new Geocoder.GeocodeListener() {
              @Override
              public void onGeocode(List<Address> addresses) {
                nativeOnGeocodeSuccess(geocodeId, flattenAddresses(addresses));
              }

              @Override
              public void onError(String errorMessage) {
                nativeOnGeocodeError(
                    geocodeId,
                    STATUS_NETWORK_ERROR,
                    errorMessage != null ? errorMessage : "Geocoder error");
              }
            });
      } catch (RuntimeException re) {
        nativeOnGeocodeError(geocodeId, STATUS_FAILED, re.getMessage());
      }
      return;
    }

    GEOCODE_EXECUTOR.execute(
        new Runnable() {
          @Override
          public void run() {
            try {
              List<Address> addresses =
                  geocoder.getFromLocation(latitude, longitude, MAX_GEOCODE_RESULTS);
              nativeOnGeocodeSuccess(geocodeId, flattenAddresses(addresses));
            } catch (IOException ioe) {
              nativeOnGeocodeError(geocodeId, STATUS_NETWORK_ERROR, ioe.getMessage());
            } catch (RuntimeException re) {
              nativeOnGeocodeError(geocodeId, STATUS_FAILED, re.getMessage());
            }
          }
        });
  }

  public static void geocodeAddress(
      final Context context,
      final long geocodeId,
      final String address,
      final String localeTag) {
    if (context == null || !Geocoder.isPresent()) {
      nativeOnGeocodeError(geocodeId, STATUS_UNSUPPORTED, "Android Geocoder is not available");
      return;
    }
    final Geocoder geocoder = new Geocoder(context, parseLocale(localeTag));
    if (Build.VERSION.SDK_INT >= 33) {
      try {
        geocoder.getFromLocationName(
            address,
            MAX_GEOCODE_RESULTS,
            new Geocoder.GeocodeListener() {
              @Override
              public void onGeocode(List<Address> addresses) {
                nativeOnGeocodeSuccess(geocodeId, flattenAddresses(addresses));
              }

              @Override
              public void onError(String errorMessage) {
                nativeOnGeocodeError(
                    geocodeId,
                    STATUS_NETWORK_ERROR,
                    errorMessage != null ? errorMessage : "Geocoder error");
              }
            });
      } catch (RuntimeException re) {
        nativeOnGeocodeError(geocodeId, STATUS_FAILED, re.getMessage());
      }
      return;
    }

    GEOCODE_EXECUTOR.execute(
        new Runnable() {
          @Override
          public void run() {
            try {
              List<Address> addresses =
                  geocoder.getFromLocationName(address, MAX_GEOCODE_RESULTS);
              nativeOnGeocodeSuccess(geocodeId, flattenAddresses(addresses));
            } catch (IOException ioe) {
              nativeOnGeocodeError(geocodeId, STATUS_NETWORK_ERROR, ioe.getMessage());
            } catch (RuntimeException re) {
              nativeOnGeocodeError(geocodeId, STATUS_FAILED, re.getMessage());
            }
          }
        });
  }

  private static native void nativeOnSingleLocationSuccess(
      long requestId,
      double latitude,
      double longitude,
      double altitude,
      double horizontalAccuracy,
      double verticalAccuracy,
      double speedMps,
      double courseDegrees,
      long timestampMs,
      boolean isMock);

  private static native void nativeOnSingleLocationError(
      long requestId, int statusOrdinal, String message);

  private static native void nativeOnLocationUpdated(
      double latitude,
      double longitude,
      double altitude,
      double horizontalAccuracy,
      double verticalAccuracy,
      double speedMps,
      double courseDegrees,
      long timestampMs,
      boolean isMock);

  private static native void nativeOnLocationFailed(int statusOrdinal, String message);

  private static native void nativeOnGeocodeSuccess(long geocodeId, String[] flatFields);

  private static native void nativeOnGeocodeError(
      long geocodeId, int statusOrdinal, String message);
}
