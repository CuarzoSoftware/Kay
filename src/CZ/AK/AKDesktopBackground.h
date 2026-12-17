#ifndef CZ_AKDESKTOPBACKGROUND_H
#define CZ_AKDESKTOPBACKGROUND_H

#include <CZ/AK/AKPicture.h>
#include <CZ/skia/core/SkColor.h>

/**
 * @brief The desktop's background the user chose (in Desk), for what shows it too: the lock
 *        screen, Launchpad…
 *
 * @code
 * const auto background { AKDesktopBackground::Load() };
 * view.setBackgroundColor(background.color);
 * view.setSizeMode(background.fit);
 * view.setImage(background.image(screenPixels));
 * @endcode
 */
struct CZ::AKDesktopBackground
{
    /** @brief Reads it. The default one if the user didn't choose any. */
    static AKDesktopBackground Load() noexcept;

    /** @brief The file it's read from (Desk's settings), to know when it changes. */
    static std::filesystem::path SettingsPath() noexcept;

    /**
     * @brief The picture, as large as needed for @p area pixels (see AKPicture::Load()). nullptr without one.
     *
     * Shared with every app showing it for the same area (see ABCore::picture()), unless @p pixels
     * are wanted (then it's decoded here). For the same image, ask for the screen's whole size.
     */
    std::shared_ptr<RImage> image(SkISize area, SkBitmap *pixels = nullptr) const noexcept;

    std::filesystem::path picture;                  ///< Empty: just the color
    AKPicture::Fit fit { AKPicture::Fit::Cover };   ///< How the picture is fitted to the screen
    SkColor color { 0xFF1F4E79 };                   ///< Behind the picture
};

#endif // CZ_AKDESKTOPBACKGROUND_H
