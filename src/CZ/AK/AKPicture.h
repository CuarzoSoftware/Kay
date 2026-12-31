#ifndef CZ_AKPICTURE_H
#define CZ_AKPICTURE_H

#include <CZ/AK/AK.h>
#include <CZ/AssetBroker/ABPicture.h>
#include <CZ/skia/core/SkBitmap.h>
#include <CZ/skia/core/SkData.h>
#include <filesystem>
#include <functional>
#include <memory>

namespace CZ { class RImage; }

/**
 * @brief Reads pictures (PNG, JPEG, WebP…): upright, as cameras say they were held, and scaled while
 *        they're decoded, so a huge photo doesn't take more memory than needed.
 *
 * Can be used from any thread, except MakeImage(), Mask(), CircleMask() and Load(). SVGs are only read by Load(). The
 * decoding is the AssetBroker's (ABPicture), which also shares pictures between apps (ABCore::picture()).
 */
namespace CZ::AKPicture
{
    /** @brief Given the size of the picture (upright), the one to make (empty: don't). */
    using SizeFor = std::function<SkISize(SkISize size)>;

    /** @brief The picture in @p data (RGBA, premultiplied), empty if it isn't one. @p sizeFor: how large, as it is by default. */
    SkBitmap Decode(const sk_sp<SkData> &data, const SizeFor &sizeFor = {}) noexcept;

    /** @brief The picture in the file @p path, see Decode(). */
    SkBitmap DecodeFile(const std::filesystem::path &path, const SizeFor &sizeFor = {}) noexcept;

    /** @brief How large the picture is (upright), without decoding it. Empty if it isn't one. */
    SkISize Size(const sk_sp<SkData> &data) noexcept;
    SkISize FileSize(const std::filesystem::path &path) noexcept;

    /** @brief The size which covers @p area (at least as large in both directions), never larger than @p size. */
    SkISize Covering(SkISize size, SkISize area) noexcept;

    /** @brief The size which fits in @p area, never larger than @p size. */
    SkISize Fitting(SkISize size, SkISize area) noexcept;

    /** @brief How a picture fills an area of another shape: Cover, Contain or Fill (see ABPicture::Fit). */
    using Fit = ABPicture::Fit;

    /** @brief The size to make a picture of @p size, to show it over @p area with @p fit: never larger than it is. */
    SkISize Fitted(SkISize size, SkISize area, Fit fit) noexcept;

    /**
     * @brief The picture in the file @p path (also an SVG), as large as it needs to be to show it over @p area pixels with @p fit.
     *
     * @param pixels If given, the picture decoded, e.g. to know its colors (empty for an SVG).
     * @return nullptr if it can't be read.
     */
    std::shared_ptr<RImage> Load(const std::filesystem::path &path, SkISize area, Fit fit, SkBitmap *pixels = nullptr) noexcept;

    /** @brief @p bitmap (from Decode()) as a texture, nullptr if it's empty or it can't be made. */
    std::shared_ptr<RImage> MakeImage(const SkBitmap &bitmap) noexcept;

    /**
     * @brief A white rectangle with round corners on transparent, of @p size pixels: e.g. for AKImage::setMask().
     *
     * Make it at the size it's shown at, in pixels: a larger one scaled down without mipmaps loses its
     * antialiasing. The ones alike are shared while someone has them.
     *
     * @param radius Of the corners, in pixels (half the size: a circle).
     */
    std::shared_ptr<RImage> Mask(SkISize size, SkScalar radius) noexcept;

    /** @brief A circle @p diameter pixels wide, see Mask(). */
    std::shared_ptr<RImage> CircleMask(Int32 diameter) noexcept;

    /** @brief Pictures with more pixels than this aren't read. */
    inline constexpr int64_t MaxPixels { ABPicture::MaxPixels };
}

#endif // CZ_AKPICTURE_H
