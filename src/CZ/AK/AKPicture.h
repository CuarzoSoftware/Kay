#ifndef CZ_AKPICTURE_H
#define CZ_AKPICTURE_H

#include <CZ/AK/AK.h>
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
 * Can be used from any thread, except MakeImage(). SVGs aren't read: see RImage::LoadFile().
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

    /** @brief @p bitmap (from Decode()) as a texture, nullptr if it's empty or it can't be made. */
    std::shared_ptr<RImage> MakeImage(const SkBitmap &bitmap) noexcept;

    /** @brief Pictures with more pixels than this aren't read. */
    inline constexpr int64_t MaxPixels { 200'000'000 };
}

#endif // CZ_AKPICTURE_H
