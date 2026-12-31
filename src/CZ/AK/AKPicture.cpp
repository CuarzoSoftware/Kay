#include <CZ/AK/AKPicture.h>
#include <CZ/AK/AKLog.h>
#include <CZ/Ream/RCore.h>
#include <CZ/Ream/RDevice.h>
#include <CZ/Ream/RImage.h>
#include <CZ/skia/codec/SkCodec.h>
#include <CZ/skia/codec/SkEncodedOrigin.h>
#include <CZ/skia/core/SkCanvas.h>
#include <CZ/skia/core/SkImage.h>
#include <CZ/skia/core/SkRRect.h>
#include <CZ/skia/core/SkStream.h>
#include <drm_fourcc.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

using namespace CZ;

SkISize AKPicture::Size(const sk_sp<SkData> &data) noexcept
{
    return ABPicture::Size(data);
}

SkISize AKPicture::FileSize(const std::filesystem::path &path) noexcept
{
    return ABPicture::FileSize(path);
}

SkISize AKPicture::Covering(SkISize size, SkISize area) noexcept
{
    return ABPicture::Covering(size, area);
}

SkISize AKPicture::Fitting(SkISize size, SkISize area) noexcept
{
    return ABPicture::Fitting(size, area);
}

SkBitmap AKPicture::DecodeFile(const std::filesystem::path &path, const SizeFor &sizeFor) noexcept
{
    return ABPicture::DecodeFile(path, sizeFor);
}

SkBitmap AKPicture::Decode(const sk_sp<SkData> &data, const SizeFor &sizeFor) noexcept
{
    return ABPicture::Decode(data, sizeFor);
}

SkISize AKPicture::Fitted(SkISize size, SkISize area, Fit fit) noexcept
{
    return ABPicture::Fitted(size, area, fit);
}

// RGBA in memory, as Decode() makes them. nullptr if the device can't use it
static const RDRMFormat *TextureFormat() noexcept
{
    auto ream { RCore::Get() };

    if (!ream || !ream->mainDevice())
        return nullptr;

    const auto &formats { ream->mainDevice()->textureFormats().formats() };
    const auto format { formats.find(DRM_FORMAT_ABGR8888) };

    if (format != formats.end())
        return &*format;

    AKLog(CZError, CZLN, "ABGR8888 isn't a texture format of the main device: pictures can't be shown");
    return nullptr;
}

std::shared_ptr<RImage> AKPicture::Load(const std::filesystem::path &path, SkISize area, Fit fit, SkBitmap *pixels) noexcept
{
    if (pixels)
        pixels->reset();

    if (path.empty() || area.isEmpty())
        return {};

    const SkBitmap bitmap { DecodeFile(path, [area, fit](SkISize size){ return AKPicture::Fitted(size, area, fit); }) };
    std::shared_ptr<RImage> image;

    if (!bitmap.isNull())
        image = MakeImage(bitmap);
    else if (const RDRMFormat *format { TextureFormat() }) // An SVG: Ream renders it
        image = RImage::LoadFile(path, *format, area);

    if (!image)
        AKLog(CZError, CZLN, "Can't load the picture {}", path.string());

    if (pixels)
        *pixels = bitmap;

    return image;
}

std::shared_ptr<RImage> AKPicture::MakeImage(const SkBitmap &bitmap) noexcept
{
    if (bitmap.isNull() || bitmap.drawsNothing())
        return {};

    const RDRMFormat *format { TextureFormat() };

    if (!format)
        return {};

    RPixelBufferInfo info {};
    info.pixels = static_cast<UInt8*>(bitmap.getPixels());
    info.stride = UInt32(bitmap.rowBytes());
    info.format = format->format();
    info.size = bitmap.dimensions();
    return RImage::MakeFromPixels(info, *format);
}

std::shared_ptr<RImage> AKPicture::Mask(SkISize size, SkScalar radius) noexcept
{
    static std::map<std::tuple<Int32, Int32, SkScalar>, std::weak_ptr<RImage>> masks;

    if (size.isEmpty())
        return {};

    const auto key { std::make_tuple(size.width(), size.height(), radius) };

    if (const auto it { masks.find(key) }; it != masks.end())
        if (auto mask { it->second.lock() })
            return mask;

    std::erase_if(masks, [](const auto &m){ return m.second.expired(); });

    // Drawn on the CPU: antialiased whatever the GPU context does
    SkBitmap bitmap;

    if (!bitmap.tryAllocPixels(SkImageInfo::Make(size, kRGBA_8888_SkColorType, kPremul_SkAlphaType)))
        return {};

    {
        SkCanvas c { bitmap };
        c.clear(SK_ColorTRANSPARENT);
        SkPaint paint;
        paint.setAntiAlias(true);
        paint.setColor(SK_ColorWHITE);
        c.drawRRect(SkRRect::MakeRectXY(SkRect::Make(size), radius, radius), paint);
    }

    auto mask { MakeImage(bitmap) };

    if (mask)
        masks[key] = mask;

    return mask;
}

std::shared_ptr<RImage> AKPicture::CircleMask(Int32 diameter) noexcept
{
    diameter = std::max(diameter, 1);
    return Mask({ diameter, diameter }, diameter / 2.f);
}
