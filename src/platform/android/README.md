# Android Runtime Seam (V2)

`core/src/platform/android/android_runtime.h` is a **private platform seam** (never added to `API_HEADERS` or the public C ABI). It decouples nativeapi from pure-C++ `ANativeActivity`, binds the main-thread `ALooper` during `Application.onCreate`, tracks the top-most live `Activity` via `jweak` without leaking across screen rotations, and routes `onActivityResult`, `onRequestPermissionsResult`, `onNewIntent`, `onConfigurationChanged`, and Activity lifecycle transitions into C++ modules.

## Standard Host Integration (`dev.nativeapi.NativeApiHost`)

Add `core/src/platform/android/java` to your Android app's Java source set (or copy `dev/nativeapi/NativeApiHost.java`). Zero third-party / AndroidX dependencies are required.

### 1. Early Process Initialization (`Application.onCreate`)

Call `NativeApiHost.initialize(this)` after loading your native library containing nativeapi core:

```java
public class MyApplication extends Application {
  @Override
  public void onCreate() {
    super.onCreate();
    System.loadLibrary("cnativeapi"); // or your app's native library name
    NativeApiHost.initialize(this);
  }
}
```

Once `initialize` returns on the Android UI main thread:

- `nativeapi::android::IsInitialized()` is `true`.
- `nativeapi::android::ApplicationContext()` returns a process-wide `GlobalRef` to the `ApplicationContext`.
- `nativeapi::RunOnMainThread(...)` immediately delivers tasks from any background `std::thread` to Android's main `ALooper`, even before the first `Activity` or frame renders.
- `Application.ActivityLifecycleCallbacks` automatically tracks the top-most `Activity` using `jweak` references (zero `GlobalRef` leaks across configuration changes / rotation) and dispatches `ActivityLifecycle` events.
- `ComponentCallbacks` automatically forwards system `Configuration` changes.
- `NativeApiHost.ProxyFragment` (a headless, retained `android.app.Fragment`) automatically launches and intercepts `startActivityForResult` and `requestPermissions`.

### 2. Forwarding `onNewIntent`

`Application.ActivityLifecycleCallbacks` does not receive `onNewIntent`, so forward it from your launcher/singleTop `Activity`:

```java
@Override
protected void onNewIntent(Intent intent) {
  super.onNewIntent(intent);
  NativeApiHost.onNewIntent(intent);
}
```

## Custom Host Integration (`extern "C"` JNI Symbols)

Custom hosts (Flutter, CrossSwift, Rust, or bespoke Activity subclasses) that do not use `dev.nativeapi.NativeApiHost` can forward directly to the exported `extern "C"` symbols:

| C / JNI Symbol | Purpose |
| --- | --- |
| `JNI_OnLoad(JavaVM*, void*)` (weak) | Automatically captures `JavaVM*` unless overridden by the host's own strong `JNI_OnLoad`. |
| `nativeapi_android_initialize(JNIEnv*, jobject app_ctx)` | Binds `JavaVM*`, `ApplicationContext`, and main-thread `ALooper` + `eventfd`. |
| `nativeapi_android_attach_activity(JNIEnv*, jobject activity)` | Pushes/promotes a `jweak` reference to `activity` on the Activity stack. |
| `nativeapi_android_detach_activity(JNIEnv*, jobject activity)` | Removes `activity` from the stack without disturbing a newer top Activity. |
| `nativeapi_android_dispatch_activity_lifecycle(JNIEnv*, jobject activity, jint event)` | Dispatches `Created(0)`..`Destroyed(5)` and updates top-Activity/active state. |
| `nativeapi_android_dispatch_new_intent(JNIEnv*, jobject intent, jboolean is_launch)` | Runs the `NewIntentHandler` chain of responsibility. |
| `nativeapi_android_dispatch_configuration_changed(JNIEnv*, jobject new_config)` | Notifies `ConfigurationChangedHandler` subscribers. |
| `nativeapi_android_dispatch_activity_result(JNIEnv*, jint request_code, jint result_code, jobject data)` | Single-shot dispatch to the callback allocated for `request_code`. |
| `nativeapi_android_dispatch_request_permissions_result(JNIEnv*, jint request_code, jobjectArray permissions, jintArray grant_results)` | Single-shot dispatch to the permission callback allocated for `request_code`. |

Equivalent `Java_dev_nativeapi_NativeApiHost_native*` JNI symbols are also exported.

## Request Code Ranges

Dynamic request codes stay strictly within positive 16-bit bounds (safe for `Activity` and `FragmentActivity`) and avoid common host app codes (`1..9999`):

- Activity results: `0x7000..0x77FF` (`28672..30719`, 2048 concurrent slots)
- Runtime permissions: `0x7800..0x7FFF` (`30720..32767`, 2048 concurrent slots)

Every allocated callback is guaranteed to execute at most once and have its underlying `std::function` (and captures) destroyed immediately upon dispatch or cancellation.

## Clipboard Image Publication (`FileProvider`)

`Clipboard::WriteImage()` (and `Clipboard::Write()` with `ClipboardData::image`) encodes a temporary PNG into `cacheDir/nativeapi_clipboard/` and publishes a read-only `content://` URI through `ClipData.newUri` using the authority `${applicationId}.nativeapi.fileprovider`. Declare the provider in `AndroidManifest.xml` (using `androidx.core.content.FileProvider`) and expose the cache subdirectory in `res/xml/nativeapi_file_paths.xml`:

```xml
<provider
    android:name="androidx.core.content.FileProvider"
    android:authorities="${applicationId}.nativeapi.fileprovider"
    android:exported="false"
    android:grantUriPermissions="true">
  <meta-data
      android:name="android.support.FILE_PROVIDER_PATHS"
      android:resource="@xml/nativeapi_file_paths" />
</provider>
```

```xml
<paths>
  <cache-path name="nativeapi_clipboard" path="nativeapi_clipboard/" />
</paths>
```

If the provider is not configured, `WriteImage()` cleans up the temporary file and returns `false`.

## Backward Compatibility (`ANativeActivity`)

Legacy pure-C++ `NativeActivity` hosts continue to call `nativeapi::android::Initialize(ANativeActivity*)` from `ANativeActivity_onCreate`, which delegates to `Initialize(JNIEnv*, jobject)`, attaches `activity->clazz`, and preserves callback chaining for `onWindowFocusChanged` and `onDestroy`.
