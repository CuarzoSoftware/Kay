#ifndef CZ_AKEMOJICATALOG_H
#define CZ_AKEMOJICATALOG_H

#include <CZ/AK/AK.h>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

/**
 * @brief The emojis the user can choose: by category, searched by name, and the ones they use most.
 * @ingroup AKCore
 *
 * Only those the system's emoji font has. AKEmojiPicker shows them.
 *
 * What the user chooses (used()) and the skin tones they pick (setTone()) are kept in
 * `$XDG_CONFIG_HOME/cuarzo/emojis`, shared by all the apps.
 */
class CZ::AKEmojiCatalog
{
public:
    /** @brief An emoji. Its strings live as long as the process. */
    struct Emoji
    {
        std::string_view text;     ///< UTF-8, without a skin tone
        std::string_view tones;    ///< The same with `\x01` where its skin tone goes, empty if it has none
        std::string_view name;     ///< English, in lower case
        std::string_view keywords; ///< Separated by `|`
    };

    struct Category
    {
        std::string_view title;
        std::vector<const Emoji*> emojis;
    };

    static constexpr int Tones { 5 };             ///< Skin tones, from 1 (light) to Tones (dark). 0: none (yellow)
    static constexpr size_t MaxFrequent { 24 };   ///< The most frequent() returns

    /** @brief The catalog, loaded the first time (it needs an AKApp, for its fonts). */
    static AKEmojiCatalog &Get() noexcept;

    /** @brief In the order they're shown. */
    const std::vector<Category> &categories() const noexcept { return m_categories; }

    /** @brief Those with all the words of @p query (or words starting with them) in their name or keywords, the best first. */
    std::vector<const Emoji*> search(std::string_view query) const noexcept;

    /** @brief The ones the user chooses most, the first one the most. */
    std::vector<const Emoji*> frequent() const noexcept;

    /** @brief The user chose @p emoji. */
    void used(const Emoji &emoji) noexcept;

    /** @brief The skin tone the user picked last for @p emoji, 0 if none. */
    int tone(const Emoji &emoji) const noexcept;
    void setTone(const Emoji &emoji, int tone) noexcept;

    /** @brief @p emoji as text (UTF-8), with that skin tone if it can have one. */
    static std::string Text(const Emoji &emoji, int tone) noexcept;

    /** @brief @p emoji with the user's tone(). */
    std::string text(const Emoji &emoji) const noexcept { return Text(emoji, tone(emoji)); }

    /** @brief Reads what the user chose again: other apps may have changed it. */
    void reload() noexcept;

private:
    AKEmojiCatalog() noexcept;
    void store() const noexcept;

    std::vector<std::vector<Emoji>> m_emojis; // By category, never changed once loaded
    std::vector<Category> m_categories;
    std::unordered_map<std::string_view, const Emoji*> m_byText;
    std::unordered_map<const Emoji*, double> m_scores;
    std::unordered_map<const Emoji*, int> m_tones;
};

#endif // CZ_AKEMOJICATALOG_H
