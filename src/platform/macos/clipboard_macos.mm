#import <Cocoa/Cocoa.h>

#include <atomic>

#include "../../clipboard_impl.h"
#include "../../foundation/log.h"
#include "drag_drop_utils_macos.h"
#include "string_utils_macos.h"

namespace nativeapi {
namespace {

bool BoardHasImage(NSPasteboard* board) {
  return [board availableTypeFromArray:[NSImage imageTypes]] != nil;
}

bool Has(NSPasteboard* board, NSPasteboardType type) {
  return [board availableTypeFromArray:@[ type ]] != nil;
}

bool ReadBoardData(NSPasteboard* board, unsigned mask, ClipboardData& data) {
  bool ok = true;
  if ((mask & clipboard_internal::FormatBit(ClipboardReadFormat::Text)) &&
      Has(board, NSPasteboardTypeString)) {
    NSString* text = [board stringForType:NSPasteboardTypeString];
    if (text && text.UTF8String)
      data.text =
          std::string(text.UTF8String, [text lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
    else
      ok = false;
  }
  if ((mask & clipboard_internal::FormatBit(ClipboardReadFormat::Html)) &&
      Has(board, NSPasteboardTypeHTML)) {
    NSString* html = [board stringForType:NSPasteboardTypeHTML];
    if (html && html.UTF8String)
      data.html =
          std::string(html.UTF8String, [html lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
    else
      ok = false;
  }
  if ((mask & clipboard_internal::FormatBit(ClipboardReadFormat::Rtf)) && Has(board, NSPasteboardTypeRTF)) {
    NSString* rtf = [board stringForType:NSPasteboardTypeRTF];
    if (rtf && rtf.UTF8String)
      data.rtf =
          std::string(rtf.UTF8String, [rtf lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
    else
      ok = false;
  }
  if ((mask & clipboard_internal::FormatBit(ClipboardReadFormat::Image)) && BoardHasImage(board)) {
    NSImage* image = [[NSImage alloc] initWithPasteboard:board];
    NSBitmapImageRep* rep = [NSBitmapImageRep imageRepWithData:[image TIFFRepresentation]];
    NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    if (png)
      data.image = Image::FromBase64(ToStdString([png base64EncodedStringWithOptions:0]));
    if (!data.image)
      ok = false;
    ReleaseIfManual(image);
  }
  if (mask & clipboard_internal::FormatBit(ClipboardReadFormat::FilePaths)) {
    NSArray* urls = [board readObjectsForClasses:@[ [NSURL class] ]
                                         options:@{
                                           NSPasteboardURLReadingFileURLsOnlyKey : @YES
                                         }];
    for (NSURL* url in urls)
      if (url.isFileURL &&
          (!url.host.length || [url.host caseInsensitiveCompare:@"localhost"] == NSOrderedSame))
        data.file_paths.push_back(ToStdString(url.path));
  }
  return ok;
}

bool WriteBoardData(NSPasteboard* board, const ClipboardData& data) {
  @autoreleasepool {
    @try {
      // Prepare all native objects before clearing the old clipboard.
      NSMutableArray* items = [NSMutableArray array];
      if (data.text || data.html || data.rtf || data.image) {
        NSPasteboardItem* item = [[NSPasteboardItem alloc] init];
        bool ok = true;
        if (data.text)
          ok = [item setString:ToNSString(*data.text) forType:NSPasteboardTypeString] && ok;
        if (data.html)
          ok = [item setString:ToNSString(*data.html) forType:NSPasteboardTypeHTML] && ok;
        if (data.rtf)
          ok = [item setString:ToNSString(*data.rtf) forType:NSPasteboardTypeRTF] && ok;
        if (data.image) {
          auto bytes = clipboard_internal::DecodeBase64(data.image->ToBase64());
          if (bytes.empty())
            ok = false;
          else
            ok = [item setData:[NSData dataWithBytes:bytes.data() length:bytes.size()]
                       forType:NSPasteboardTypePNG] &&
                 ok;
        }
        if (ok)
          [items addObject:item];
        ReleaseIfManual(item);
        if (!ok)
          return false;
      }
      for (const auto& path : data.file_paths) {
        NSURL* url = [NSURL fileURLWithPath:ToNSString(path)];
        if (!url)
          return false;
        // NSURL writes a separate native item for each file.
        [items addObject:url];
      }
      [board clearContents];
      if (items.count == 0) {
        return true;
      }
      if (![board writeObjects:items]) {
        NATIVEAPI_LOG_WARN("Clipboard", "NSPasteboard writeObjects failed");
        return false;
      }
      return true;
    } @catch (NSException* exception) {
      NATIVEAPI_LOG_ERROR("Clipboard", "Exception writing pasteboard: "
                                           << (exception.reason ? [exception.reason UTF8String]
                                                                : "unknown"));
      return false;
    }
  }
}

bool WriteBoardCustomFormatBase64(NSPasteboard* board,
                                  const std::string& format,
                                  const std::string& base64_data) {
  @autoreleasepool {
    @try {
      auto bytes = clipboard_internal::DecodeBase64(base64_data);
      if (bytes.empty() && !base64_data.empty())
        return false;
      NSPasteboardType type = ToNSString(format);
      NSData* data = [NSData dataWithBytes:bytes.data() length:bytes.size()];
      [board clearContents];
      if ([board setData:data forType:type] != YES) {
        NATIVEAPI_LOG_WARN("Clipboard", "NSPasteboard setData failed for format '" << format << "'");
        return false;
      }
      return true;
    } @catch (NSException* exception) {
      NATIVEAPI_LOG_ERROR("Clipboard",
                          "Exception writing custom pasteboard format '"
                              << format << "': "
                              << (exception.reason ? [exception.reason UTF8String] : "unknown"));
      return false;
    }
  }
}

bool IsBoardConcealed(NSPasteboard* board) {
  @autoreleasepool {
    NSArray<NSPasteboardType>* markers = @[
      @"org.nspasteboard.ConcealedType",
      @"org.nspasteboard.AutoGeneratedType",
      @"com.agilebits.onepassword",
    ];
    return [board availableTypeFromArray:markers] != nil;
  }
}

bool BoardHasFormat(NSPasteboard* board, ClipboardReadFormat format) {
  @autoreleasepool {
    switch (format) {
      case ClipboardReadFormat::Text:
        return Has(board, NSPasteboardTypeString);
      case ClipboardReadFormat::Html:
        return Has(board, NSPasteboardTypeHTML);
      case ClipboardReadFormat::Rtf:
        return Has(board, NSPasteboardTypeRTF);
      case ClipboardReadFormat::Image:
        return BoardHasImage(board);
      case ClipboardReadFormat::FilePaths:
        return Has(board, NSPasteboardTypeFileURL);
      default:
        return false;
    }
  }
}

}  // namespace

struct Clipboard::Impl::Platform {
  explicit Platform(Impl* impl) : impl(impl) {}
  Impl* impl;
  NSTimer* timer = nil;
  NSInteger revision = 0;
};

Clipboard::Impl::Impl(Clipboard* owner)
    : owner(owner), platform(std::make_unique<Platform>(this)) {}
Clipboard::Impl::~Impl() {
  Stop();
}
bool Clipboard::IsSupported() {
  return true;
}
bool Clipboard::IsChangeMonitoringSupported() {
  return true;
}

void Clipboard::Impl::Read(unsigned mask, std::function<void(bool, ClipboardData)> callback) {
  const NSInteger revision = [NSPasteboard generalPasteboard].changeCount;
  RunOnMainThread([mask, revision, callback = std::move(callback)] {
    @autoreleasepool {
      ClipboardData data;
      bool ok = true;
      @try {
        NSPasteboard* board = [NSPasteboard generalPasteboard];

        if ((mask & Bit(ClipboardReadFormat::Text)) && Has(board, NSPasteboardTypeString)) {
          NSString* text = [board stringForType:NSPasteboardTypeString];
          if (text && text.UTF8String)
            data.text = std::string(text.UTF8String,
                                    [text lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
          else
            ok = false;
        }
        if ((mask & Bit(ClipboardReadFormat::Html)) && Has(board, NSPasteboardTypeHTML)) {
          NSString* html = [board stringForType:NSPasteboardTypeHTML];
          if (html && html.UTF8String)
            data.html = std::string(html.UTF8String,
                                    [html lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
          else
            ok = false;
        }
        if ((mask & Bit(ClipboardReadFormat::Rtf)) && Has(board, NSPasteboardTypeRTF)) {
          NSString* rtf = [board stringForType:NSPasteboardTypeRTF];
          if (rtf && rtf.UTF8String)
            data.rtf = std::string(rtf.UTF8String,
                                   [rtf lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
          else
            ok = false;
        }
        if ((mask & Bit(ClipboardReadFormat::Image)) && BoardHasImage(board)) {
          NSImage* image = [[NSImage alloc] initWithPasteboard:board];
          NSBitmapImageRep* rep = [NSBitmapImageRep imageRepWithData:[image TIFFRepresentation]];
          NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
          if (png)
            data.image = Image::FromBase64(ToStdString([png base64EncodedStringWithOptions:0]));
          if (!data.image)
            ok = false;
          ReleaseIfManual(image);
        }
        if (mask & Bit(ClipboardReadFormat::FilePaths)) {
          NSArray* urls = [board readObjectsForClasses:@[ [NSURL class] ]
                                               options:@{
                                                 NSPasteboardURLReadingFileURLsOnlyKey : @YES
                                               }];
          for (NSURL* url in urls)
            if (url.isFileURL && (!url.host.length ||
                                  [url.host caseInsensitiveCompare:@"localhost"] == NSOrderedSame))
              data.file_paths.push_back(ToStdString(url.path));
        }
        ok = ok && revision == board.changeCount && clipboard_internal::ValidData(data);
      } @catch (NSException* exception) {
        NATIVEAPI_LOG_ERROR("Clipboard", "Exception reading pasteboard: "
                                             << (exception.reason ? [exception.reason UTF8String]
                                                                  : "unknown"));
        ok = false;
      }
      callback(ok, ok ? std::move(data) : ClipboardData{});
    }
  });
}

bool Clipboard::Impl::Write(const ClipboardData& data) {
  @autoreleasepool {
    @try {
      // Prepare all native objects before clearing the old clipboard.
      NSMutableArray* items = [NSMutableArray array];
      if (data.text || data.html || data.rtf || data.image) {
        NSPasteboardItem* item = [[NSPasteboardItem alloc] init];
        bool ok = true;
        if (data.text)
          ok = [item setString:ToNSString(*data.text) forType:NSPasteboardTypeString] && ok;
        if (data.html)
          ok = [item setString:ToNSString(*data.html) forType:NSPasteboardTypeHTML] && ok;
        if (data.rtf)
          ok = [item setString:ToNSString(*data.rtf) forType:NSPasteboardTypeRTF] && ok;
        if (data.image) {
          auto bytes = clipboard_internal::DecodeBase64(data.image->ToBase64());
          if (bytes.empty())
            ok = false;
          else
            ok = [item setData:[NSData dataWithBytes:bytes.data() length:bytes.size()]
                       forType:NSPasteboardTypePNG] &&
                 ok;
        }
        if (ok)
          [items addObject:item];
        ReleaseIfManual(item);
        if (!ok)
          return false;
      }
      for (const auto& path : data.file_paths) {
        NSURL* url = [NSURL fileURLWithPath:ToNSString(path)];
        if (!url)
          return false;
        // NSURL writes a separate native item for each file.
        [items addObject:url];
      }
      NSPasteboard* board = [NSPasteboard generalPasteboard];
      [board clearContents];
      if (items.count == 0) {
        return true;
      }
      if (![board writeObjects:items]) {
        NATIVEAPI_LOG_WARN("Clipboard", "NSPasteboard writeObjects failed");
        return false;
      }
      return true;
    } @catch (NSException* exception) {
      NATIVEAPI_LOG_ERROR("Clipboard", "Exception writing pasteboard: "
                                           << (exception.reason ? [exception.reason UTF8String]
                                                                : "unknown"));
      return false;
    }
  }
}

void Clipboard::Impl::ReadCustomFormatBase64(
    const std::string& format,
    std::function<void(bool, std::optional<std::string>)> callback) {
  const NSInteger revision = [NSPasteboard generalPasteboard].changeCount;
  RunOnMainThread([format, revision, callback = std::move(callback)] {
    @autoreleasepool {
      std::optional<std::string> result;
      bool ok = true;
      @try {
        NSPasteboard* board = [NSPasteboard generalPasteboard];
        NSPasteboardType type = ToNSString(format);
        if (Has(board, type)) {
          NSData* data = [board dataForType:type];
          if (data) {
            result = clipboard_internal::Base64(static_cast<const unsigned char*>(data.bytes),
                                                data.length);
          } else {
            ok = false;
          }
        }
        ok = ok && revision == board.changeCount;
      } @catch (NSException* exception) {
        NATIVEAPI_LOG_ERROR("Clipboard", "Exception reading pasteboard: "
                                             << (exception.reason ? [exception.reason UTF8String]
                                                                  : "unknown"));
        ok = false;
      }
      callback(ok, ok ? std::move(result) : std::nullopt);
    }
  });
}

bool Clipboard::Impl::WriteCustomFormatBase64(const std::string& format,
                                              const std::string& base64_data) {
  @autoreleasepool {
    @try {
      auto bytes = clipboard_internal::DecodeBase64(base64_data);
      if (bytes.empty() && !base64_data.empty())
        return false;
      NSPasteboard* board = [NSPasteboard generalPasteboard];
      NSPasteboardType type = ToNSString(format);
      NSData* data = [NSData dataWithBytes:bytes.data() length:bytes.size()];
      [board clearContents];
      if ([board setData:data forType:type] != YES) {
        NATIVEAPI_LOG_WARN("Clipboard", "NSPasteboard setData failed for format '" << format << "'");
        return false;
      }
      return true;
    } @catch (NSException* exception) {
      NATIVEAPI_LOG_ERROR("Clipboard",
                          "Exception writing custom pasteboard format '"
                              << format << "': "
                              << (exception.reason ? [exception.reason UTF8String] : "unknown"));
      return false;
    }
  }
}

int64_t Clipboard::Impl::GetChangeCount() const {
  return static_cast<int64_t>([NSPasteboard generalPasteboard].changeCount);
}

bool Clipboard::Impl::IsConcealed() const {
  @autoreleasepool {
    NSPasteboard* board = [NSPasteboard generalPasteboard];
    NSArray<NSPasteboardType>* markers = @[
      @"org.nspasteboard.ConcealedType",
      @"org.nspasteboard.AutoGeneratedType",
      @"com.agilebits.onepassword",
    ];
    return [board availableTypeFromArray:markers] != nil;
  }
}

bool Clipboard::Impl::HasFormat(ClipboardReadFormat format) const {
  @autoreleasepool {
    NSPasteboard* board = [NSPasteboard generalPasteboard];
    switch (format) {
      case ClipboardReadFormat::Text:
        return Has(board, NSPasteboardTypeString);
      case ClipboardReadFormat::Html:
        return Has(board, NSPasteboardTypeHTML);
      case ClipboardReadFormat::Rtf:
        return Has(board, NSPasteboardTypeRTF);
      case ClipboardReadFormat::Image:
        return BoardHasImage(board);
      case ClipboardReadFormat::FilePaths:
        return Has(board, NSPasteboardTypeFileURL);
      default:
        return false;
    }
  }
}

bool Clipboard::Impl::HasCustomFormat(const std::string& format) const {
  @autoreleasepool {
    NSPasteboard* board = [NSPasteboard generalPasteboard];
    return Has(board, ToNSString(format));
  }
}

bool Clipboard::Impl::Start() {
  if (platform->timer)
    return true;
  platform->revision = [NSPasteboard generalPasteboard].changeCount;
  auto* state = platform.get();
  platform->timer = RetainIfManual([NSTimer
      timerWithTimeInterval:0.1
                    repeats:YES
                      block:^(NSTimer*) {
                        const NSInteger revision = [NSPasteboard generalPasteboard].changeCount;
                        if (state->revision != revision) {
                          state->revision = revision;
                          state->impl->Changed();
                        }
                      }]);
  [[NSRunLoop mainRunLoop] addTimer:platform->timer forMode:NSRunLoopCommonModes];
  return platform->timer != nil;
}

void Clipboard::Impl::Stop() {
  if (platform->timer) {
    [platform->timer invalidate];
    ReleaseIfManual(platform->timer);
    platform->timer = nil;
  }
  monitoring = false;
}

// ---------------------------------------------------------------------------
// ClipboardScope (macOS NSPasteboard)
// ---------------------------------------------------------------------------

struct ClipboardScope::Impl::Platform {
  Impl* impl = nullptr;
  NSPasteboard* board = nil;
  std::string name;
  bool is_unique = false;
  bool released = false;
  std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
  NSTimer* timer = nil;
  NSInteger revision = 0;
};

ClipboardScope::Impl::Impl() : platform(std::make_unique<Platform>()) {
  platform->impl = this;
}

ClipboardScope::Impl::~Impl() {
  Release();
}

bool ClipboardScope::IsSupported() {
  return true;
}

std::unique_ptr<ClipboardScope::Impl> ClipboardScope::Impl::CreateUnique() {
  @autoreleasepool {
    @try {
      NSPasteboard* board = [NSPasteboard pasteboardWithUniqueName];
      if (!board)
        return nullptr;
      auto impl = std::make_unique<ClipboardScope::Impl>();
      impl->platform->board = RetainIfManual(board);
      impl->platform->name = ToStdString(board.name);
      impl->platform->is_unique = true;
      return impl;
    } @catch (NSException* exception) {
      NATIVEAPI_LOG_ERROR("Clipboard", "Exception creating unique pasteboard: "
                                           << (exception.reason ? [exception.reason UTF8String]
                                                                : "unknown"));
      return nullptr;
    }
  }
}

std::unique_ptr<ClipboardScope::Impl> ClipboardScope::Impl::FromName(const std::string& name) {
  @autoreleasepool {
    @try {
      NSString* ns_name = ToNSString(name);
      if (!ns_name || [ns_name isEqualToString:NSPasteboardNameGeneral])
        return nullptr;
      NSPasteboard* board = [NSPasteboard pasteboardWithName:ns_name];
      if (!board || board == [NSPasteboard generalPasteboard])
        return nullptr;
      auto impl = std::make_unique<ClipboardScope::Impl>();
      impl->platform->board = RetainIfManual(board);
      impl->platform->name = name;
      impl->platform->is_unique = false;
      return impl;
    } @catch (NSException* exception) {
      NATIVEAPI_LOG_ERROR("Clipboard", "Exception opening named pasteboard '"
                                           << name << "': "
                                           << (exception.reason ? [exception.reason UTF8String]
                                                                : "unknown"));
      return nullptr;
    }
  }
}

std::string ClipboardScope::Impl::GetName() const {
  return platform->released ? std::string{} : platform->name;
}

bool ClipboardScope::Impl::IsUnique() const {
  return platform->is_unique;
}

bool ClipboardScope::Impl::IsReleased() const {
  return platform->released || !platform->board;
}

void ClipboardScope::Impl::Release() {
  if (platform->released)
    return;
  Stop();
  platform->alive->store(false);
  platform->released = true;
  platform->name.clear();
  if (platform->board) {
    @autoreleasepool {
      if (platform->is_unique)
        [platform->board releaseGlobally];
      ReleaseIfManual(platform->board);
    }
    platform->board = nil;
  }
}

void ClipboardScope::Impl::Read(unsigned mask, std::function<void(bool, ClipboardData)> callback) {
  if (IsReleased()) {
    RunOnMainThread([callback = std::move(callback)] { callback(false, ClipboardData{}); });
    return;
  }
  NSPasteboard* board = RetainIfManual(platform->board);
  const NSInteger revision = board.changeCount;
  auto alive = platform->alive;
  RunOnMainThread([board, mask, revision, alive = std::move(alive),
                   callback = std::move(callback)] {
    @autoreleasepool {
      ClipboardData data;
      bool ok = alive->load();
      if (ok) {
        @try {
          ok = ReadBoardData(board, mask, data) && revision == board.changeCount &&
               clipboard_internal::ValidData(data);
        } @catch (NSException* exception) {
          NATIVEAPI_LOG_ERROR("Clipboard", "Exception reading isolated pasteboard: "
                                               << (exception.reason ? [exception.reason UTF8String]
                                                                    : "unknown"));
          ok = false;
        }
      }
      ReleaseIfManual(board);
      callback(ok, ok ? std::move(data) : ClipboardData{});
    }
  });
}

void ClipboardScope::Impl::ReadCustomFormatBase64(
    const std::string& format,
    std::function<void(bool, std::optional<std::string>)> callback) {
  if (IsReleased()) {
    RunOnMainThread([callback = std::move(callback)] { callback(false, std::nullopt); });
    return;
  }
  NSPasteboard* board = RetainIfManual(platform->board);
  const NSInteger revision = board.changeCount;
  auto alive = platform->alive;
  RunOnMainThread([board, format, revision, alive = std::move(alive),
                   callback = std::move(callback)] {
    @autoreleasepool {
      std::optional<std::string> result;
      bool ok = alive->load();
      if (ok) {
        @try {
          NSPasteboardType type = ToNSString(format);
          if (Has(board, type)) {
            NSData* data = [board dataForType:type];
            if (data) {
              result = clipboard_internal::Base64(static_cast<const unsigned char*>(data.bytes),
                                                  data.length);
            } else {
              ok = false;
            }
          }
          ok = ok && revision == board.changeCount;
        } @catch (NSException* exception) {
          NATIVEAPI_LOG_ERROR("Clipboard", "Exception reading isolated pasteboard: "
                                               << (exception.reason ? [exception.reason UTF8String]
                                                                    : "unknown"));
          ok = false;
        }
      }
      ReleaseIfManual(board);
      callback(ok, ok ? std::move(result) : std::nullopt);
    }
  });
}

bool ClipboardScope::Impl::Write(const ClipboardData& data) {
  if (IsReleased())
    return false;
  return WriteBoardData(platform->board, data);
}

bool ClipboardScope::Impl::WriteCustomFormatBase64(const std::string& format,
                                                   const std::string& base64_data) {
  if (IsReleased())
    return false;
  return WriteBoardCustomFormatBase64(platform->board, format, base64_data);
}

int64_t ClipboardScope::Impl::GetChangeCount() const {
  if (IsReleased())
    return 0;
  return static_cast<int64_t>(platform->board.changeCount);
}

bool ClipboardScope::Impl::IsConcealed() const {
  if (IsReleased())
    return false;
  return IsBoardConcealed(platform->board);
}

bool ClipboardScope::Impl::HasFormat(ClipboardReadFormat format) const {
  if (IsReleased())
    return false;
  return BoardHasFormat(platform->board, format);
}

bool ClipboardScope::Impl::HasCustomFormat(const std::string& format) const {
  if (IsReleased())
    return false;
  @autoreleasepool {
    return Has(platform->board, ToNSString(format));
  }
}

bool ClipboardScope::Impl::Start() {
  if (IsReleased())
    return false;
  if (platform->timer)
    return true;
  platform->revision = platform->board.changeCount;
  auto* state = platform.get();
  platform->timer = RetainIfManual([NSTimer
      timerWithTimeInterval:0.1
                    repeats:YES
                      block:^(NSTimer*) {
                        if (state->released || !state->board)
                          return;
                        const NSInteger revision = state->board.changeCount;
                        if (state->revision != revision) {
                          state->revision = revision;
                          state->impl->Changed();
                        }
                      }]);
  [[NSRunLoop mainRunLoop] addTimer:platform->timer forMode:NSRunLoopCommonModes];
  return platform->timer != nil;
}

void ClipboardScope::Impl::Stop() {
  if (platform->timer) {
    [platform->timer invalidate];
    ReleaseIfManual(platform->timer);
    platform->timer = nil;
  }
  monitoring = false;
}

}  // namespace nativeapi
