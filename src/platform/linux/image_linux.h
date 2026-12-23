#pragma once

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <memory>
#include <string>
#include <vector>

#include "../../image.h"

namespace nativeapi {

// Internal Linux factory to wrap an existing GdkPixbuf without PNG/Base64 round-trips.
// When adopt_ref is true, ownership of one GObject reference on |pixbuf| is transferred
// (even if creation fails, |pixbuf| is unreffed); otherwise |pixbuf| is reffed.
std::shared_ptr<Image> CreateImageFromGdkPixbuf(GdkPixbuf* pixbuf,
                                                bool adopt_ref = false,
                                                const std::string& format = "PNG");

// Internal Linux helper to encode an Image directly to PNG bytes without Base64 round-trips.
bool EncodeImageToPngBytes(const Image& image, std::vector<unsigned char>& out_png);

}  // namespace nativeapi
