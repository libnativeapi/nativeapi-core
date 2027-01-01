#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>
#include <gtk/gtk.h>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "../../foundation/geometry.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../image_utils.h"
#include "image_linux.h"

namespace nativeapi {

namespace {

struct PendingPixbufCreate {
  GdkPixbuf* pixbuf = nullptr;
  bool adopt_ref = false;
  const std::string* format = nullptr;
};

thread_local PendingPixbufCreate* t_pending_pixbuf = nullptr;

}  // namespace

// Linux-specific implementation of Image class using GdkPixbuf
class Image::Impl {
 public:
  GdkPixbuf* pixbuf_;
  std::string source_;
  Size size_;
  std::string format_;

  Impl() : pixbuf_(nullptr), size_({0, 0}), format_("Unknown") {}

  ~Impl() {
    if (pixbuf_) {
      g_object_unref(pixbuf_);
    }
  }

  Impl(const Impl& other)
      : pixbuf_(nullptr), source_(other.source_), size_(other.size_), format_(other.format_) {
    if (other.pixbuf_) {
      pixbuf_ = gdk_pixbuf_copy(other.pixbuf_);
    }
  }

  Impl& operator=(const Impl& other) {
    if (this != &other) {
      if (pixbuf_) {
        g_object_unref(pixbuf_);
      }
      pixbuf_ = nullptr;
      source_ = other.source_;
      size_ = other.size_;
      format_ = other.format_;
      if (other.pixbuf_) {
        pixbuf_ = gdk_pixbuf_copy(other.pixbuf_);
      }
    }
    return *this;
  }
};

Image::Image() : pimpl_(std::make_unique<Impl>()) {}

Image::~Image() = default;

Image::Image(const Image& other) : pimpl_(std::make_unique<Impl>(*other.pimpl_)) {}

Image::Image(Image&& other) noexcept : pimpl_(std::move(other.pimpl_)) {}

std::shared_ptr<Image> Image::FromFile(const std::string& file_path) {
  auto image = std::shared_ptr<Image>(new Image());

  GError* error = nullptr;
  GdkPixbuf* pixbuf = gdk_pixbuf_new_from_file(file_path.c_str(), &error);

  if (pixbuf) {
    image->pimpl_->pixbuf_ = pixbuf;
    image->pimpl_->source_ = file_path;

    // Get actual image size
    int width = gdk_pixbuf_get_width(pixbuf);
    int height = gdk_pixbuf_get_height(pixbuf);
    image->pimpl_->size_ = {static_cast<double>(width), static_cast<double>(height)};

    // Determine format from file extension
    size_t dotPos = file_path.find_last_of('.');
    if (dotPos != std::string::npos) {
      std::string extension = file_path.substr(dotPos + 1);
      // Convert to lowercase
      for (auto& c : extension) {
        c = std::tolower(c);
      }

      if (extension == "png") {
        image->pimpl_->format_ = "PNG";
      } else if (extension == "jpg" || extension == "jpeg") {
        image->pimpl_->format_ = "JPEG";
      } else if (extension == "gif") {
        image->pimpl_->format_ = "GIF";
      } else if (extension == "bmp") {
        image->pimpl_->format_ = "BMP";
      } else if (extension == "tiff" || extension == "tif") {
        image->pimpl_->format_ = "TIFF";
      } else if (extension == "ico") {
        image->pimpl_->format_ = "ICO";
      } else if (extension == "svg") {
        image->pimpl_->format_ = "SVG";
      } else if (extension == "xpm") {
        image->pimpl_->format_ = "XPM";
      } else {
        image->pimpl_->format_ = "Unknown";
      }
    }
  } else {
    NATIVEAPI_LOG_ERROR("Image",
                        "gdk_pixbuf_new_from_file failed for '"
                            << file_path << "': " << (error ? error->message : "unknown"));
    if (error) {
      g_error_free(error);
    }
    return nullptr;
  }

  return image;
}

std::shared_ptr<Image> Image::FromBytes(const std::vector<uint8_t>& data) {
  if (data.empty()) {
    return nullptr;
  }
  GError* error = nullptr;
  GInputStream* stream = g_memory_input_stream_new_from_data(data.data(), data.size(), nullptr);
  GdkPixbuf* pixbuf = gdk_pixbuf_new_from_stream(stream, nullptr, &error);
  g_object_unref(stream);
  if (!pixbuf) {
    NATIVEAPI_LOG_ERROR("Image",
                        "gdk_pixbuf_new_from_stream failed for raw bytes: "
                            << (error ? error->message : "unknown"));
    if (error) {
      g_error_free(error);
    }
    return nullptr;
  }
  auto image = std::shared_ptr<Image>(new Image());
  image->pimpl_->pixbuf_ = pixbuf;
  image->pimpl_->size_ = {static_cast<double>(gdk_pixbuf_get_width(pixbuf)),
                          static_cast<double>(gdk_pixbuf_get_height(pixbuf))};
  image->pimpl_->format_ = detail::DetectImageFormatFromBytes(data.data(), data.size());
  return image;
}

// Helper function to decode base64
static std::vector<unsigned char> DecodeBase64(const std::string& base64_data) {
  std::vector<unsigned char> result;

  gsize out_len = 0;
  guchar* decoded = g_base64_decode(base64_data.c_str(), &out_len);

  if (decoded && out_len > 0) {
    result.assign(decoded, decoded + out_len);
    g_free(decoded);
  }

  return result;
}

std::shared_ptr<Image> Image::FromBase64(const std::string& base64_data) {
  if (t_pending_pixbuf) {
    auto* pending = t_pending_pixbuf;
    t_pending_pixbuf = nullptr;
    if (!pending->pixbuf) {
      return nullptr;
    }
    auto image = std::shared_ptr<Image>(new Image());
    if (!pending->adopt_ref) {
      g_object_ref(pending->pixbuf);
    }
    image->pimpl_->pixbuf_ = pending->pixbuf;
    image->pimpl_->size_ = {static_cast<double>(gdk_pixbuf_get_width(pending->pixbuf)),
                            static_cast<double>(gdk_pixbuf_get_height(pending->pixbuf))};
    image->pimpl_->format_ = pending->format ? *pending->format : "PNG";
    return image;
  }

  auto image = std::shared_ptr<Image>(new Image());

  // Remove data URI prefix if present
  std::string cleanBase64 = base64_data;
  size_t commaPos = base64_data.find(',');
  if (commaPos != std::string::npos) {
    cleanBase64 = base64_data.substr(commaPos + 1);
  }

  // Decode base64
  std::vector<unsigned char> imageData = DecodeBase64(cleanBase64);

  if (!imageData.empty()) {
    GError* error = nullptr;
    GInputStream* stream =
        g_memory_input_stream_new_from_data(imageData.data(), imageData.size(), nullptr);

    GdkPixbuf* pixbuf = gdk_pixbuf_new_from_stream(stream, nullptr, &error);
    g_object_unref(stream);

    if (pixbuf) {
      image->pimpl_->pixbuf_ = pixbuf;
      image->pimpl_->source_ = base64_data;

      // Get actual image size
      int width = gdk_pixbuf_get_width(pixbuf);
      int height = gdk_pixbuf_get_height(pixbuf);
      image->pimpl_->size_ = {static_cast<double>(width), static_cast<double>(height)};

      // Default assumption for base64 images
      image->pimpl_->format_ = "PNG";
    } else {
      NATIVEAPI_LOG_ERROR("Image",
                          "gdk_pixbuf_new_from_stream failed: "
                              << (error ? error->message : "unknown"));
      if (error) {
        g_error_free(error);
      }
      return nullptr;
    }
  } else {
    return nullptr;
  }

  return image;
}

Size Image::GetSize() const {
  return pimpl_->size_;
}

std::string Image::GetFormat() const {
  return pimpl_->format_;
}

// Helper function to encode to base64
static std::string EncodeBase64(const unsigned char* data, size_t length) {
  gchar* encoded = g_base64_encode(data, length);
  std::string result(encoded);
  g_free(encoded);
  return result;
}

std::string Image::ToBase64() const {
  if (!pimpl_->pixbuf_) {
    return "";
  }

  gchar* buffer = nullptr;
  gsize buffer_size = 0;
  GError* error = nullptr;

  // Save pixbuf to PNG in memory
  gboolean success =
      gdk_pixbuf_save_to_buffer(pimpl_->pixbuf_, &buffer, &buffer_size, "png", &error, nullptr);

  if (!success || !buffer) {
    NATIVEAPI_LOG_ERROR("Image",
                        "gdk_pixbuf_save_to_buffer failed: "
                            << (error ? error->message : "unknown"));
    if (error) {
      g_error_free(error);
    }
    if (buffer) {
      g_free(buffer);
    }
    return "";
  }

  // Convert to base64
  std::string base64String = EncodeBase64(reinterpret_cast<unsigned char*>(buffer), buffer_size);
  g_free(buffer);

  return "data:image/png;base64," + base64String;
}

std::vector<uint8_t> Image::ToPngData() const {
  std::vector<unsigned char> png;
  if (!EncodeImageToPngBytes(*this, png)) {
    return {};
  }
  return std::vector<uint8_t>(png.begin(), png.end());
}

std::shared_ptr<Image> Image::MakeThumbnail(int max_pixel_size) const {
  if (max_pixel_size <= 0 || !pimpl_->pixbuf_) {
    return nullptr;
  }
  GdkPixbuf* oriented = gdk_pixbuf_apply_embedded_orientation(pimpl_->pixbuf_);
  if (!oriented) {
    return nullptr;
  }
  const int src_w = gdk_pixbuf_get_width(oriented);
  const int src_h = gdk_pixbuf_get_height(oriented);
  int dst_w = 0;
  int dst_h = 0;
  detail::ComputeScaledDimensions(src_w, src_h, max_pixel_size, dst_w, dst_h);
  if (dst_w <= 0 || dst_h <= 0) {
    g_object_unref(oriented);
    return nullptr;
  }
  GdkPixbuf* target = oriented;
  if (dst_w != src_w || dst_h != src_h) {
    target = gdk_pixbuf_scale_simple(oriented, dst_w, dst_h, GDK_INTERP_BILINEAR);
    g_object_unref(oriented);
    if (!target) {
      return nullptr;
    }
  }
  auto image = std::shared_ptr<Image>(new Image());
  image->pimpl_->pixbuf_ = target;
  image->pimpl_->size_ = {static_cast<double>(dst_w), static_cast<double>(dst_h)};
  image->pimpl_->format_ = pimpl_->format_;
  return image;
}

ImageRGBABuffer Image::DecodeOrientedRGBA(int max_dimension) const {
  ImageRGBABuffer result;
  if (max_dimension < 0 || !pimpl_->pixbuf_) {
    return result;
  }
  GdkPixbuf* oriented = gdk_pixbuf_apply_embedded_orientation(pimpl_->pixbuf_);
  if (!oriented) {
    return result;
  }
  const int src_w = gdk_pixbuf_get_width(oriented);
  const int src_h = gdk_pixbuf_get_height(oriented);
  int dst_w = 0;
  int dst_h = 0;
  detail::ComputeScaledDimensions(src_w, src_h, max_dimension, dst_w, dst_h);
  if (dst_w <= 0 || dst_h <= 0) {
    g_object_unref(oriented);
    return result;
  }
  GdkPixbuf* scaled = oriented;
  if (dst_w != src_w || dst_h != src_h) {
    scaled = gdk_pixbuf_scale_simple(oriented, dst_w, dst_h, GDK_INTERP_BILINEAR);
    g_object_unref(oriented);
    if (!scaled) {
      return result;
    }
  }
  GdkPixbuf* rgba = scaled;
  if (!gdk_pixbuf_get_has_alpha(scaled) || gdk_pixbuf_get_n_channels(scaled) != 4) {
    rgba = gdk_pixbuf_add_alpha(scaled, FALSE, 0, 0, 0);
    g_object_unref(scaled);
    if (!rgba) {
      return result;
    }
  }
  const int width = gdk_pixbuf_get_width(rgba);
  const int height = gdk_pixbuf_get_height(rgba);
  const int rowstride = gdk_pixbuf_get_rowstride(rgba);
  const guchar* src_pixels = gdk_pixbuf_get_pixels(rgba);
  if (width > 0 && height > 0 && src_pixels) {
    const size_t row_bytes = static_cast<size_t>(width) * 4;
    std::vector<uint8_t> pixels(row_bytes * static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) {
      std::memcpy(pixels.data() + static_cast<size_t>(y) * row_bytes,
                  src_pixels + static_cast<size_t>(y) * static_cast<size_t>(rowstride), row_bytes);
    }
    result.width = width;
    result.height = height;
    result.pixels = std::move(pixels);
  }
  g_object_unref(rgba);
  return result;
}

bool Image::SaveToFile(const std::string& file_path) const {
  if (!pimpl_->pixbuf_) {
    return false;
  }

  // Determine file type from extension
  size_t dotPos = file_path.find_last_of('.');
  std::string type = "png";  // default

  if (dotPos != std::string::npos) {
    std::string extension = file_path.substr(dotPos + 1);
    // Convert to lowercase
    for (auto& c : extension) {
      c = std::tolower(c);
    }

    if (extension == "jpg" || extension == "jpeg") {
      type = "jpeg";
    } else if (extension == "png") {
      type = "png";
    } else if (extension == "bmp") {
      type = "bmp";
    } else if (extension == "ico") {
      type = "ico";
    } else if (extension == "tiff" || extension == "tif") {
      type = "tiff";
    }
  }

  GError* error = nullptr;
  gboolean success = FALSE;

  if (type == "jpeg") {
    // For JPEG, specify quality
    success = gdk_pixbuf_save(pimpl_->pixbuf_, file_path.c_str(), type.c_str(), &error, "quality",
                              "90", nullptr);
  } else {
    success = gdk_pixbuf_save(pimpl_->pixbuf_, file_path.c_str(), type.c_str(), &error, nullptr);
  }

  if (!success) {
    NATIVEAPI_LOG_ERROR("Image",
                        "gdk_pixbuf_save failed for '"
                            << file_path << "': " << (error ? error->message : "unknown"));
  }
  if (error) {
    g_error_free(error);
  }

  return success == TRUE;
}

void* Image::GetNativeObjectInternal() const {
  return pimpl_->pixbuf_;
}

std::shared_ptr<Image> CreateImageFromGdkPixbuf(GdkPixbuf* pixbuf,
                                                bool adopt_ref,
                                                const std::string& format) {
  if (!pixbuf) {
    return nullptr;
  }
  PendingPixbufCreate pending{pixbuf, adopt_ref, &format};
  t_pending_pixbuf = &pending;
  auto result = Image::FromBase64(std::string());
  t_pending_pixbuf = nullptr;
  return result;
}

bool EncodeImageToPngBytes(const Image& image, std::vector<unsigned char>& out_png) {
  out_png.clear();
  auto* pixbuf = static_cast<GdkPixbuf*>(image.GetNativeObject());
  if (!pixbuf) {
    return false;
  }
  gchar* buffer = nullptr;
  gsize buffer_size = 0;
  GError* error = nullptr;
  const gboolean success =
      gdk_pixbuf_save_to_buffer(pixbuf, &buffer, &buffer_size, "png", &error, nullptr);
  if (!success || !buffer || buffer_size == 0) {
    NATIVEAPI_LOG_ERROR("Image",
                        "gdk_pixbuf_save_to_buffer failed: "
                            << (error ? error->message : "unknown"));
    g_clear_error(&error);
    g_free(buffer);
    return false;
  }
  out_png.assign(reinterpret_cast<const unsigned char*>(buffer),
                 reinterpret_cast<const unsigned char*>(buffer) + buffer_size);
  g_free(buffer);
  return true;
}

}  // namespace nativeapi
