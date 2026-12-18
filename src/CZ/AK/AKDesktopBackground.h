#ifndef CZ_AKDESKTOPBACKGROUND_H
#define CZ_AKDESKTOPBACKGROUND_H

#include <CZ/AK/AKPicture.h>
#include <CZ/Core/CZColorScheme.h>
#include <CZ/skia/core/SkColor.h>
#include <optional>
#include <vector>

/**
 * @brief The desktop's background the user chose (in Desk or Settings), for what shows it too:
 *        the lock screen, Launchpad…
 *
 * It's the `[Background]` group of Desk's settings (see SettingsPath()):
 *
 * @code
 * [Background]
 * Picture=/usr/share/cz-desk/Wallpapers/Cuarzo_day.jpg
 * NightPicture=/usr/share/cz-desk/Wallpapers/Cuarzo_night.jpg
 * Appearance=Automatic
 * UsePicture=true
 * Fit=Cover
 * Color=#1F4E79
 * @endcode
 *
 * A wallpaper can have a day and a night version (like macOS's Light and Dark Desktop pictures):
 * `NightPicture`, shown instead of `Picture` in dark mode (`Appearance=Automatic`), or always
 * (`Night`; `Day` always shows `Picture`). In the wallpaper folders (see WallpaperDirs()) such
 * pairs are two files with the same base name and the suffixes `_day` and `_night` (see
 * SplitName()). Without a `Picture` key (nothing chosen yet), the default pair (DefaultPictures()).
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
    /// Which of the day and night pictures is shown (see nightPicture).
    enum class Appearance
    {
        Automatic, ///< The night one in dark mode
        Day,       ///< Always the day one
        Night      ///< Always the night one
    };

    /**
     * @brief Reads it, the picture shown chosen for @p scheme (by default the desktop's, see
     *        CZColorSchemeMonitor). The default one if the user didn't choose any.
     */
    static AKDesktopBackground Load(std::optional<CZColorScheme> scheme = std::nullopt) noexcept;

    /** @brief The file it's read from (Desk's settings), to know when it changes. */
    static std::filesystem::path SettingsPath() noexcept;

    /**
     * @brief Writes it to SettingsPath(): its `[Background]` group only, the rest of the file
     *        (Desk's other settings) is kept. Desk and the others follow the file.
     *
     * @return false if it couldn't be written (logged).
     */
    bool save() const noexcept;

    /**
     * @brief The picture, as large as needed for @p area pixels (see AKPicture::Load()). nullptr without one.
     *
     * Shared with every app showing it for the same area (see ABCore::picture()), unless @p pixels
     * are wanted (then it's decoded here). For the same image, ask for the screen's whole size.
     */
    std::shared_ptr<RImage> image(SkISize area, SkBitmap *pixels = nullptr) const noexcept;

    /**
     * @brief Whether picture is no longer the one to show: the desktop switched between light and
     *        dark mode since it was loaded, and it has a night picture shown in dark mode.
     */
    bool stale() const noexcept;

    /// The picture shown with @p appearance in @p scheme (@p night if there's one and it's its turn).
    static const std::filesystem::path &PictureFor(const std::filesystem::path &day, const std::filesystem::path &night,
                                                   Appearance appearance, CZColorScheme scheme) noexcept;

    /// The folders with wallpapers: `cz-desk/Wallpapers` (Cuarzo's) and `backgrounds` (the system's,
    /// other desktops', and the user's in ~/.local/share/backgrounds) of each XDG data dir, the
    /// user's first. Only those that exist.
    static std::vector<std::filesystem::path> WallpaperDirs() noexcept;

    /// Whether @p path is in one of the WallpaperDirs() (kept there, unlike a photo that may go away).
    static bool IsWallpaper(const std::filesystem::path &path) noexcept;

    /// Day and night versions of a picture's name.
    enum class Version { Still, Day, Night };

    /**
     * @brief The base name of a wallpaper file and which version it is: `Cuarzo_day.jpg` is
     *        `Cuarzo`, Day; `Cuarzo_night.jpg` `Cuarzo`, Night (also `_light` and `_dark`);
     *        `Beach.jpg` `Beach`, Still.
     */
    static std::pair<std::string, Version> SplitName(const std::filesystem::path &path) noexcept;

    /// The wallpaper installed with Cuarzo (`cz-desk/Wallpapers/Cuarzo_day.jpg` and `_night`), shown
    /// until one is chosen. Empty if not installed.
    static std::pair<std::filesystem::path, std::filesystem::path> DefaultPictures() noexcept;

    std::filesystem::path picture;                  ///< The one shown now (see Load()). Empty: just the color
    std::filesystem::path dayPicture;               ///< Picture= (shown by day, or always without a night one)
    std::filesystem::path nightPicture;             ///< NightPicture= (empty: none)
    Appearance appearance { Appearance::Automatic };
    bool usePicture { true };                       ///< False: just the color (picture is then empty)
    AKPicture::Fit fit { AKPicture::Fit::Cover };   ///< How the picture is fitted to the screen
    SkColor color { 0xFF1F4E79 };                   ///< Behind the picture
    CZColorScheme scheme { CZColorScheme::Light };  ///< The one picture was chosen for
};

#endif // CZ_AKDESKTOPBACKGROUND_H
