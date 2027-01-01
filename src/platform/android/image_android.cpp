#include <fstream>
#include <iterator>
#include "../../clipboard_impl.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../image_utils.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

jobject CreateOrientedScaledAndroidBitmap(JNIEnv* env,
                                          jobject src_bitmap,
                                          int exif_orientation,
                                          int max_dimension,
                                          int& out_w,
                                          int& out_h) {
  out_w = 0;
  out_h = 0;
  if (!env || !src_bitmap) return nullptr;
  auto bmp_cls = env->GetObjectClass(src_bitmap);
  auto get_w = env->GetMethodID(bmp_cls, "getWidth", "()I");
  auto get_h = env->GetMethodID(bmp_cls, "getHeight", "()I");
  if (android::ClearException(env) || !get_w || !get_h) return nullptr;
  const int src_w = static_cast<int>(env->CallIntMethod(src_bitmap, get_w));
  const int src_h = static_cast<int>(env->CallIntMethod(src_bitmap, get_h));
  if (android::ClearException(env) || src_w <= 0 || src_h <= 0) return nullptr;

  const bool swap_axes = exif_orientation >= 5 && exif_orientation <= 8;
  const int oriented_w = swap_axes ? src_h : src_w;
  const int oriented_h = swap_axes ? src_w : src_h;
  int dst_w = 0;
  int dst_h = 0;
  detail::ComputeScaledDimensions(oriented_w, oriented_h, max_dimension, dst_w, dst_h);
  if (dst_w <= 0 || dst_h <= 0) return nullptr;

  auto matrix_cls = env->FindClass("android/graphics/Matrix");
  auto matrix_ctor = matrix_cls ? env->GetMethodID(matrix_cls, "<init>", "()V") : nullptr;
  auto post_rotate = matrix_cls ? env->GetMethodID(matrix_cls, "postRotate", "(F)Z") : nullptr;
  auto post_scale = matrix_cls ? env->GetMethodID(matrix_cls, "postScale", "(FF)Z") : nullptr;
  auto bitmap_cls = env->FindClass("android/graphics/Bitmap");
  auto create_bitmap =
      bitmap_cls
          ? env->GetStaticMethodID(
                bitmap_cls, "createBitmap",
                "(Landroid/graphics/Bitmap;IIIILandroid/graphics/Matrix;Z)Landroid/graphics/Bitmap;")
          : nullptr;
  if (android::ClearException(env) || !matrix_ctor || !post_rotate || !post_scale ||
      !create_bitmap) {
    return nullptr;
  }

  auto matrix = env->NewObject(matrix_cls, matrix_ctor);
  if (android::ClearException(env) || !matrix) return nullptr;
  switch (exif_orientation) {
    case 2: env->CallBooleanMethod(matrix, post_scale, -1.0f, 1.0f); break;
    case 3: env->CallBooleanMethod(matrix, post_rotate, 180.0f); break;
    case 4:
      env->CallBooleanMethod(matrix, post_rotate, 180.0f);
      env->CallBooleanMethod(matrix, post_scale, -1.0f, 1.0f);
      break;
    case 5:
      env->CallBooleanMethod(matrix, post_rotate, 90.0f);
      env->CallBooleanMethod(matrix, post_scale, -1.0f, 1.0f);
      break;
    case 6: env->CallBooleanMethod(matrix, post_rotate, 90.0f); break;
    case 7:
      env->CallBooleanMethod(matrix, post_rotate, 270.0f);
      env->CallBooleanMethod(matrix, post_scale, -1.0f, 1.0f);
      break;
    case 8: env->CallBooleanMethod(matrix, post_rotate, 270.0f); break;
    default: break;
  }
  if (dst_w != oriented_w || dst_h != oriented_h) {
    const float sx = static_cast<float>(dst_w) / static_cast<float>(oriented_w);
    const float sy = static_cast<float>(dst_h) / static_cast<float>(oriented_h);
    env->CallBooleanMethod(matrix, post_scale, sx, sy);
  }
  if (android::ClearException(env)) return nullptr;

  jobject result = env->CallStaticObjectMethod(bitmap_cls, create_bitmap, src_bitmap, 0, 0, src_w,
                                               src_h, matrix, JNI_TRUE);
  if (android::ClearException(env) || !result) return nullptr;
  out_w = static_cast<int>(env->CallIntMethod(result, get_w));
  out_h = static_cast<int>(env->CallIntMethod(result, get_h));
  if (android::ClearException(env) || out_w <= 0 || out_h <= 0) return nullptr;
  return result;
}

}  // namespace

class Image::Impl {
 public:
  jobject bitmap = nullptr;
  Size size{0, 0};
  std::string format = "PNG";
  int exif_orientation = 1;
  ~Impl() {
    android::Environment scope;
    if (scope && bitmap)
      scope.get()->DeleteGlobalRef(bitmap);
  }
};
Image::Image() : pimpl_(std::make_unique<Impl>()) {}
Image::~Image() = default;
Image::Image(const Image& other) : Image() {
  android::Environment scope;
  if (scope && other.pimpl_ && other.pimpl_->bitmap) {
    pimpl_->bitmap = scope.get()->NewGlobalRef(other.pimpl_->bitmap);
    android::ClearException(scope.get());
    pimpl_->size = other.pimpl_->size;
    pimpl_->format = other.pimpl_->format;
    pimpl_->exif_orientation = other.pimpl_->exif_orientation;
  }
}
Image::Image(Image&& other) noexcept : pimpl_(std::move(other.pimpl_)) {}
std::shared_ptr<Image> Image::FromFile(const std::string& path) {
  std::ifstream file(std::filesystem::u8path(path), std::ios::binary);
  if (!file) {
    NATIVEAPI_LOG_ERROR("Image", "Failed to open image file: " << path);
    return nullptr;
  }
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
  if (file.bad()) {
    NATIVEAPI_LOG_ERROR("Image", "Failed to read image file: " << path);
    return nullptr;
  }
  return FromBytes(bytes);
}
std::shared_ptr<Image> Image::FromBase64(const std::string& base64) {
  auto decoded = clipboard_internal::DecodeBase64(base64);
  if (decoded.empty())
    return nullptr;
  std::vector<uint8_t> bytes(decoded.begin(), decoded.end());
  return FromBytes(bytes);
}
std::shared_ptr<Image> Image::FromBytes(const std::vector<uint8_t>& bytes) {
  if (bytes.empty())
    return nullptr;
  android::Environment scope;
  if (!scope)
    return nullptr;
  auto* env = scope.get();
  auto factory = env->FindClass("android/graphics/BitmapFactory");
  auto method = factory ? env->GetStaticMethodID(factory, "decodeByteArray",
                                                 "([BII)Landroid/graphics/Bitmap;")
                        : nullptr;
  if (android::ClearException(env)) {
    NATIVEAPI_LOG_ERROR("Image", "JNI exception looking up BitmapFactory.decodeByteArray");
    return nullptr;
  }
  std::vector<unsigned char> raw(bytes.begin(), bytes.end());
  auto data = android::ToJavaBytes(env, raw);
  if (!method || !data) {
    NATIVEAPI_LOG_ERROR("Image", "BitmapFactory.decodeByteArray or byte array unavailable");
    return nullptr;
  }
  auto bitmap =
      env->CallStaticObjectMethod(factory, method, data, 0, static_cast<jint>(bytes.size()));
  if (android::ClearException(env) || !bitmap) {
    NATIVEAPI_LOG_ERROR("Image", "BitmapFactory.decodeByteArray failed");
    return nullptr;
  }
  auto cls = env->GetObjectClass(bitmap);
  auto width = env->GetMethodID(cls, "getWidth", "()I");
  auto height = env->GetMethodID(cls, "getHeight", "()I");
  if (android::ClearException(env) || !width || !height) {
    NATIVEAPI_LOG_ERROR("Image", "JNI lookup failed for Bitmap.getWidth/getHeight");
    return nullptr;
  }
  auto image = std::shared_ptr<Image>(new Image());
  image->pimpl_->size = {static_cast<double>(env->CallIntMethod(bitmap, width)),
                         static_cast<double>(env->CallIntMethod(bitmap, height))};
  image->pimpl_->format = detail::DetectImageFormatFromBytes(bytes.data(), bytes.size());
  if (image->pimpl_->format == "Unknown") image->pimpl_->format = "PNG";
  image->pimpl_->exif_orientation = detail::ReadExifOrientation(bytes.data(), bytes.size());
  image->pimpl_->bitmap = env->NewGlobalRef(bitmap);
  if (android::ClearException(env) || !image->pimpl_->bitmap) {
    NATIVEAPI_LOG_ERROR("Image", "NewGlobalRef failed for decoded Bitmap");
    return nullptr;
  }
  return image;
}
Size Image::GetSize() const {
  return pimpl_ ? pimpl_->size : Size{0, 0};
}
std::string Image::GetFormat() const {
  return GetNativeObjectInternal() ? pimpl_->format : "";
}
std::vector<uint8_t> Image::ToPngData() const {
  android::Environment scope;
  if (!scope || !GetNativeObjectInternal())
    return {};
  auto* env = scope.get();
  auto stream_class = env->FindClass("java/io/ByteArrayOutputStream");
  auto format_class = env->FindClass("android/graphics/Bitmap$CompressFormat");
  auto bitmap_class = env->GetObjectClass(pimpl_->bitmap);
  if (android::ClearException(env) || !stream_class || !format_class || !bitmap_class) {
    NATIVEAPI_LOG_ERROR("Image", "ToPngData JNI class lookup failed");
    return {};
  }
  auto ctor = env->GetMethodID(stream_class, "<init>", "()V");
  auto field =
      env->GetStaticFieldID(format_class, "PNG", "Landroid/graphics/Bitmap$CompressFormat;");
  auto compress =
      env->GetMethodID(bitmap_class, "compress",
                       "(Landroid/graphics/Bitmap$CompressFormat;ILjava/io/OutputStream;)Z");
  auto extract = env->GetMethodID(stream_class, "toByteArray", "()[B");
  if (android::ClearException(env) || !ctor || !field || !compress || !extract) {
    NATIVEAPI_LOG_ERROR("Image", "ToPngData JNI method/field lookup failed");
    return {};
  }
  auto stream = env->NewObject(stream_class, ctor);
  auto format = env->GetStaticObjectField(format_class, field);
  if (android::ClearException(env) || !stream || !format) {
    NATIVEAPI_LOG_ERROR("Image", "ToPngData failed to create ByteArrayOutputStream or format");
    return {};
  }
  auto ok = env->CallBooleanMethod(pimpl_->bitmap, compress, format, 100, stream);
  if (android::ClearException(env) || !ok) {
    NATIVEAPI_LOG_ERROR("Image", "Bitmap.compress to PNG failed");
    return {};
  }
  auto data = static_cast<jbyteArray>(env->CallObjectMethod(stream, extract));
  if (android::ClearException(env) || !data) {
    NATIVEAPI_LOG_ERROR("Image", "ByteArrayOutputStream.toByteArray failed");
    return {};
  }
  auto bytes = android::FromJavaBytes(env, data);
  return std::vector<uint8_t>(bytes.begin(), bytes.end());
}
std::string Image::ToBase64() const {
  auto bytes = ToPngData();
  return bytes.empty()
             ? ""
             : "data:image/png;base64," + clipboard_internal::Base64(bytes.data(), bytes.size());
}
std::shared_ptr<Image> Image::MakeThumbnail(int max_pixel_size) const {
  if (max_pixel_size <= 0 || !GetNativeObjectInternal()) return nullptr;
  android::Environment scope;
  if (!scope) return nullptr;
  auto* env = scope.get();
  int out_w = 0;
  int out_h = 0;
  jobject thumb = CreateOrientedScaledAndroidBitmap(env, pimpl_->bitmap, pimpl_->exif_orientation,
                                                    max_pixel_size, out_w, out_h);
  if (!thumb) return nullptr;
  auto image = std::shared_ptr<Image>(new Image());
  image->pimpl_->size = {static_cast<double>(out_w), static_cast<double>(out_h)};
  image->pimpl_->format = pimpl_->format;
  image->pimpl_->exif_orientation = 1;
  image->pimpl_->bitmap = env->NewGlobalRef(thumb);
  if (android::ClearException(env) || !image->pimpl_->bitmap) return nullptr;
  return image;
}
ImageRGBABuffer Image::DecodeOrientedRGBA(int max_dimension) const {
  ImageRGBABuffer result;
  if (max_dimension < 0 || !GetNativeObjectInternal()) return result;
  android::Environment scope;
  if (!scope) return result;
  auto* env = scope.get();
  int out_w = 0;
  int out_h = 0;
  jobject target = CreateOrientedScaledAndroidBitmap(env, pimpl_->bitmap, pimpl_->exif_orientation,
                                                     max_dimension, out_w, out_h);
  if (!target) return result;
  auto cls = env->GetObjectClass(target);
  auto get_pixels = env->GetMethodID(cls, "getPixels", "([IIIIIII)V");
  if (android::ClearException(env) || !get_pixels) return result;
  const jsize count = static_cast<jsize>(out_w) * static_cast<jsize>(out_h);
  jintArray arr = env->NewIntArray(count);
  if (android::ClearException(env) || !arr) return result;
  env->CallVoidMethod(target, get_pixels, arr, 0, out_w, 0, 0, out_w, out_h);
  if (android::ClearException(env)) return result;
  std::vector<jint> argb(static_cast<size_t>(count));
  env->GetIntArrayRegion(arr, 0, count, argb.data());
  if (android::ClearException(env)) return result;
  std::vector<uint8_t> pixels(static_cast<size_t>(count) * 4);
  for (size_t i = 0; i < argb.size(); ++i) {
    const uint32_t px = static_cast<uint32_t>(argb[i]);
    pixels[i * 4 + 0] = static_cast<uint8_t>((px >> 16) & 0xFF);
    pixels[i * 4 + 1] = static_cast<uint8_t>((px >> 8) & 0xFF);
    pixels[i * 4 + 2] = static_cast<uint8_t>(px & 0xFF);
    pixels[i * 4 + 3] = static_cast<uint8_t>((px >> 24) & 0xFF);
  }
  result.width = out_w;
  result.height = out_h;
  result.pixels = std::move(pixels);
  return result;
}
bool Image::SaveToFile(const std::string& path) const {
  auto bytes = ToPngData();
  if (bytes.empty())
    return false;
  std::ofstream output(std::filesystem::u8path(path), std::ios::binary);
  output.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  if (!output.good()) {
    NATIVEAPI_LOG_ERROR("Image", "Failed to write image file: " << path);
    return false;
  }
  return true;
}
void* Image::GetNativeObjectInternal() const {
  return pimpl_ ? pimpl_->bitmap : nullptr;
}
}  // namespace nativeapi
