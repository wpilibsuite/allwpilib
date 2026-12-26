// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Image.hpp"
#include "wpi/util/PixelFormat.hpp"
#include "wpi/util/RawFrame.h"
#include "wpi/util/SmallVector.hpp"
#include "wpi/util/mutex.hpp"

namespace wpi::cs {

class SourceImpl;

std::unique_ptr<Image> CreateImageFromBGRA(wpi::cs::SourceImpl* source,
                                           size_t width, size_t height,
                                           size_t stride, const uint8_t* data);

class Frame {
  friend class SourceImpl;

 public:
  using Time = int64_t;

 private:
  struct Impl {
    explicit Impl(SourceImpl& source_) : source(source_) {}

    wpi::util::recursive_mutex mutex;
    std::atomic_int refcount{0};
    Time time{0};
    WPI_TimestampSource timeSource{WPI_TIMESRC_UNKNOWN};
    SourceImpl& source;
    std::string error;
    wpi::util::SmallVector<Image*, 4> images;
    std::vector<int> compressionParams;
  };

 public:
  Frame() noexcept = default;

  Frame(SourceImpl& source, std::string_view error, Time time,
        WPI_TimestampSource timeSrc);

  Frame(SourceImpl& source, std::unique_ptr<Image> image, Time time,
        WPI_TimestampSource timeSrc);

  Frame(const Frame& frame) noexcept : m_impl{frame.m_impl} {
    if (m_impl) {
      ++m_impl->refcount;
    }
  }

  Frame(Frame&& other) noexcept : Frame() { swap(*this, other); }

  ~Frame() { DecRef(); }

  Frame& operator=(Frame other) noexcept {
    swap(*this, other);
    return *this;
  }

  explicit operator bool() const { return m_impl && m_impl->error.empty(); }

  friend void swap(Frame& first, Frame& second) noexcept {
    using std::swap;
    swap(first.m_impl, second.m_impl);
  }

  Time GetTime() const { return m_impl ? m_impl->time : 0; }
  WPI_TimestampSource GetTimeSource() const {
    return m_impl ? m_impl->timeSource : WPI_TIMESRC_UNKNOWN;
  }

  std::string_view GetError() const {
    if (!m_impl) {
      return {};
    }
    return m_impl->error;
  }

  int GetOriginalWidth() const {
    if (!m_impl) {
      return 0;
    }
    std::scoped_lock lock(m_impl->mutex);
    if (m_impl->images.empty()) {
      return 0;
    }
    return m_impl->images[0]->width;
  }

  int GetOriginalHeight() const {
    if (!m_impl) {
      return 0;
    }
    std::scoped_lock lock(m_impl->mutex);
    if (m_impl->images.empty()) {
      return 0;
    }
    return m_impl->images[0]->height;
  }

  wpi::util::PixelFormat GetOriginalPixelFormat() const {
    if (!m_impl) {
      return wpi::util::PixelFormat::UNKNOWN;
    }
    std::scoped_lock lock(m_impl->mutex);
    if (m_impl->images.empty()) {
      return wpi::util::PixelFormat::UNKNOWN;
    }
    return m_impl->images[0]->pixelFormat;
  }

  int GetOriginalJpegQuality() const {
    if (!m_impl) {
      return 0;
    }
    std::scoped_lock lock(m_impl->mutex);
    if (m_impl->images.empty()) {
      return 0;
    }
    return m_impl->images[0]->jpegQuality;
  }

  Image* GetExistingImage(size_t i = 0) const {
    if (!m_impl) {
      return nullptr;
    }
    std::scoped_lock lock(m_impl->mutex);
    if (i >= m_impl->images.size()) {
      return nullptr;
    }
    return m_impl->images[i];
  }

  Image* GetExistingImage(int width, int height) const {
    if (!m_impl) {
      return nullptr;
    }
    std::scoped_lock lock(m_impl->mutex);
    for (auto i : m_impl->images) {
      if (i->Is(width, height)) {
        return i;
      }
    }
    return nullptr;
  }

  Image* GetExistingImage(int width, int height,
                          wpi::util::PixelFormat pixelFormat) const {
    if (!m_impl) {
      return nullptr;
    }
    std::scoped_lock lock(m_impl->mutex);
    for (auto i : m_impl->images) {
      if (i->Is(width, height, pixelFormat)) {
        return i;
      }
    }
    return nullptr;
  }

  Image* GetExistingImage(int width, int height,
                          wpi::util::PixelFormat pixelFormat,
                          int jpegQuality) const {
    if (!m_impl) {
      return nullptr;
    }
    std::scoped_lock lock(m_impl->mutex);
    for (auto i : m_impl->images) {
      if (i->Is(width, height, pixelFormat, jpegQuality)) {
        return i;
      }
    }
    return nullptr;
  }

  Image* GetNearestImage(int width, int height) const;
  Image* GetNearestImage(int width, int height,
                         wpi::util::PixelFormat pixelFormat,
                         int jpegQuality = -1) const;

  Image* Convert(Image* image, wpi::util::PixelFormat pixelFormat) {
    if (pixelFormat == wpi::util::PixelFormat::MJPEG) {
      return nullptr;
    }
    return ConvertImpl(image, pixelFormat, -1, 80);
  }
  Image* ConvertToMJPEG(Image* image, int requiredQuality,
                        int defaultQuality = 80) {
    return ConvertImpl(image, wpi::util::PixelFormat::MJPEG, requiredQuality,
                       defaultQuality);
  }
  Image* ConvertMJPEGToBGR(Image* image);
  Image* ConvertMJPEGToGray(Image* image);
  Image* ConvertYUYVToBGR(Image* image);
  Image* ConvertYUYVToGray(Image* image);
  Image* ConvertUYVYToBGR(Image* image);
  Image* ConvertUYVYToGray(Image* image);
  Image* ConvertBGRToRGB565(Image* image);
  Image* ConvertRGB565ToBGR(Image* image);
  Image* ConvertBGRToGray(Image* image);
  Image* ConvertGrayToBGR(Image* image);
  Image* ConvertBGRToMJPEG(Image* image, int quality);
  Image* ConvertGrayToMJPEG(Image* image, int quality);
  Image* ConvertGrayToY16(Image* image);
  Image* ConvertY16ToGray(Image* image);
  Image* ConvertBGRToBGRA(Image* image);

  Image* GetImage(int width, int height, wpi::util::PixelFormat pixelFormat) {
    if (pixelFormat == wpi::util::PixelFormat::MJPEG) {
      return nullptr;
    }
    return GetImageImpl(width, height, pixelFormat, -1, 80);
  }
  Image* GetImageMJPEG(int width, int height, int requiredQuality,
                       int defaultQuality = 80) {
    return GetImageImpl(width, height, wpi::util::PixelFormat::MJPEG,
                        requiredQuality, defaultQuality);
  }

  bool GetCv(cv::Mat& image, wpi::util::PixelFormat pixelFormat) {
    return GetCv(image, GetOriginalWidth(), GetOriginalHeight(), pixelFormat);
  }
  bool GetCv(cv::Mat& image, int width, int height,
             wpi::util::PixelFormat pixelFormat);

 private:
  Image* DecodeJpeg(Image* image, wpi::util::PixelFormat format);
  Image* ConvertImpl(Image* image, wpi::util::PixelFormat pixelFormat,
                     int requiredJpegQuality, int defaultJpegQuality);
  Image* GetImageImpl(int width, int height, wpi::util::PixelFormat pixelFormat,
                      int requiredJpegQuality, int defaultJpegQuality);
  void DecRef() {
    if (m_impl && --(m_impl->refcount) == 0) {
      ReleaseFrame();
    }
  }
  void ReleaseFrame();

  Impl* m_impl{nullptr};
};

}  // namespace wpi::cs
