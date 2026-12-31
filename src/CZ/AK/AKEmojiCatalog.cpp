#include <CZ/AK/AKEmojiCatalog.h>
#include <CZ/AK/AKApp.h>
#include <CZ/AK/AKEmoji.h>
#include <CZ/skia/core/SkFontMgr.h>
#include <CZ/skia/core/SkTypeface.h>
#include <CZ/skia/modules/skparagraph/include/ParagraphBuilder.h>
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <locale>
#include <unistd.h>

namespace CZ { extern const char *const AKEmojiData[][2]; } // See scripts/emoji/generate.py

using namespace CZ;

static constexpr char ToneMark { '\x01' };

// Each time one is chosen the others count a bit less: the ones not used anymore leave in the end
static constexpr double Decay { 0.98 };
static constexpr double Forgotten { 0.05 };

/// The part of @p text up to @p separator, taken out of it.
static std::string_view Take(std::string_view &text, char separator) noexcept
{
    const size_t end { text.find(separator) };
    const std::string_view part { text.substr(0, end) };
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    return part;
}

/* ------------------------------------------- The font ------------------------------------------- */

namespace
{
/// Tells which emojis the font has.
class Font
{
public:
    Font() noexcept
    {
        auto app { AKApp::Get() };

        if (!app || !app->fontManager() || AKEmojiFamily().isEmpty())
            return;

        m_face = app->fontManager()->matchFamilyStyle(AKEmojiFamily().c_str(), {});
        m_width = width("😀");
    }

    bool has(std::string_view emoji, int version) const noexcept
    {
        int32_t first { -1 };
        AKNextCharacter(emoji, 0, &first);

        if (!m_face || first < 0 || m_face->unicharToGlyph(first) == 0)
            return false;

        // Recent ones may be a sequence of others, which the font shows one after the other if it
        // doesn't have it. Laying out them all would take too long: any font has the older ones
        return version < 140 || width(emoji) < m_width * 1.5f;
    }

private:
    static SkScalar width(std::string_view text) noexcept
    {
        using namespace skia::textlayout;
        TextStyle style;
        style.setFontFamilies({ AKEmojiFamily() });
        style.setFontSize(20.f);
        auto builder { ParagraphBuilder::make({}, AKApp::Get()->fontCollection()) };

        if (!builder)
            return 0.f;

        AKAddText(*builder, style, text);
        auto paragraph { builder->Build() };
        paragraph->layout(10000.f);
        return paragraph->getMaxIntrinsicWidth();
    }

    sk_sp<SkTypeface> m_face;
    SkScalar m_width { 0.f };
};
}

/* ------------------------------------------- Catalog -------------------------------------------- */

AKEmojiCatalog &AKEmojiCatalog::Get() noexcept
{
    static AKEmojiCatalog catalog;
    return catalog;
}

AKEmojiCatalog::AKEmojiCatalog() noexcept
{
    const Font font;

    for (size_t i = 0; AKEmojiData[i][0]; i++)
    {
        std::string_view lines { AKEmojiData[i][1] };
        std::vector<Emoji> emojis;

        while (!lines.empty())
        {
            std::string_view line { Take(lines, '\n') };
            const std::string_view since { Take(line, '\t') };
            int version { 0 };
            std::from_chars(since.data(), since.data() + since.size(), version);

            Emoji emoji;
            emoji.text = Take(line, '\t');
            emoji.tones = Take(line, '\t');
            emoji.name = Take(line, '\t');
            emoji.keywords = line;

            if (font.has(emoji.text, version))
                emojis.push_back(emoji);
        }

        if (emojis.empty())
            continue;

        Category &category { m_categories.emplace_back() };
        category.title = AKEmojiData[i][0];

        for (const Emoji &emoji : m_emojis.emplace_back(std::move(emojis)))
        {
            category.emojis.push_back(&emoji);
            m_byText[emoji.text] = &emoji;
        }
    }

    reload();
}

std::string AKEmojiCatalog::Text(const Emoji &emoji, int tone) noexcept
{
    if (tone < 1 || tone > Tones || emoji.tones.empty())
        return std::string(emoji.text);

    std::string text;

    for (char c : emoji.tones)
    {
        if (c != ToneMark)
            text += c;
        else
        {
            text += "\xF0\x9F\x8F"; // U+1F3FB to U+1F3FF
            text += char(0xBB + tone - 1);
        }
    }

    return text;
}

/* -------------------------------------------- Search -------------------------------------------- */

/// How well @p word matches one of the words of @p text: 2 it's one, 1 the start of one, 0 none.
static int Match(std::string_view text, std::string_view word) noexcept
{
    int best { 0 };

    for (size_t pos = text.find(word); pos != std::string_view::npos; pos = text.find(word, pos + 1))
    {
        const auto letter { [&](size_t i){ return i < text.size() && (std::isalnum(uint8_t(text[i])) || uint8_t(text[i]) >= 0x80); } };

        if (pos > 0 && letter(pos - 1))
            continue;

        best = std::max(best, letter(pos + word.size()) ? 1 : 2);
    }

    return best;
}

std::vector<const AKEmojiCatalog::Emoji*> AKEmojiCatalog::search(std::string_view query) const noexcept
{
    std::string lower { query };
    std::transform(lower.begin(), lower.end(), lower.begin(), [](char c){ return uint8_t(c) < 0x80 ? char(std::tolower(c)) : c; });

    std::vector<std::string_view> words;

    for (std::string_view rest { lower }; !rest.empty(); )
        if (const std::string_view word { Take(rest, ' ') }; !word.empty())
            words.push_back(word);

    if (words.empty())
        return {};

    std::vector<std::pair<int, const Emoji*>> found;

    for (const Category &category : m_categories)
        for (const Emoji *emoji : category.emojis)
        {
            int score { 0 };

            for (const std::string_view word : words)
            {
                // Its name counts more than its keywords
                const int name { Match(emoji->name, word) }, keyword { Match(emoji->keywords, word) };

                if (name == 0 && keyword == 0)
                {
                    score = -1;
                    break;
                }

                score += std::max(name * 3, keyword * 2);
            }

            // The emoji itself (e.g. pasted)
            if (score >= 0 || emoji->text == query)
                found.emplace_back(score, emoji);
        }

    // All the words in the name: the shortest names first, which have little else ("heart": "red
    // heart" before "heart with arrow"). The others stay in the catalog's order
    const int named { int(words.size()) * 6 };
    std::stable_sort(found.begin(), found.end(), [named](const auto &a, const auto &b){
        if (a.first != b.first)
            return a.first > b.first;

        return a.first == named && a.second->name.size() < b.second->name.size();
    });

    std::vector<const Emoji*> emojis;
    emojis.reserve(found.size());

    for (const auto &[score, emoji] : found)
        emojis.push_back(emoji);

    return emojis;
}

/* ------------------------------------------ The user's ------------------------------------------ */

static std::filesystem::path StoredPath() noexcept
{
    const char *config { getenv("XDG_CONFIG_HOME") };
    const char *home { getenv("HOME") };
    const std::filesystem::path dir { config && *config ? std::filesystem::path(config) : std::filesystem::path(home ? home : "/tmp") / ".config" };
    return dir / "cuarzo" / "emojis";
}

void AKEmojiCatalog::reload() noexcept
{
    m_scores.clear();
    m_tones.clear();

    // Each line: the emoji, how much it's used and its skin tone
    std::ifstream file { StoredPath() };
    std::string line;

    while (std::getline(file, line))
    {
        std::string_view rest { line };
        const auto it { m_byText.find(Take(rest, '\t')) };

        if (it == m_byText.end())
            continue;

        // Not strtod(): it'd read them with the locale's decimal separator
        const std::string_view score { Take(rest, '\t') };
        double used { 0.0 };
        std::from_chars(score.data(), score.data() + score.size(), used);
        int tone { 0 };
        std::from_chars(rest.data(), rest.data() + rest.size(), tone);

        if (used > 0.0 && used < 1e6)
            m_scores[it->second] = used;

        if (tone >= 1 && tone <= Tones && !it->second->tones.empty())
            m_tones[it->second] = tone;
    }
}

void AKEmojiCatalog::store() const noexcept
{
    const std::filesystem::path path { StoredPath() };
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);

    // Replaced at once: another app may be reading it
    const std::filesystem::path temporary { path.string() + "." + std::to_string(getpid()) };

    {
        std::ofstream file { temporary, std::ios::trunc };
        file.imbue(std::locale::classic());

        for (const Category &category : m_categories)
            for (const Emoji *emoji : category.emojis)
            {
                const auto score { m_scores.find(emoji) };
                const int tone { this->tone(*emoji) };

                if (score != m_scores.end() || tone != 0)
                    file << emoji->text << '\t' << (score != m_scores.end() ? score->second : 0.0) << '\t' << tone << '\n';
            }

        if (!file.flush())
        {
            file.close();
            std::filesystem::remove(temporary, ec);
            return;
        }
    }

    std::filesystem::rename(temporary, path, ec);

    if (ec)
        std::filesystem::remove(temporary, ec);
}

std::vector<const AKEmojiCatalog::Emoji*> AKEmojiCatalog::frequent() const noexcept
{
    std::vector<std::pair<const Emoji*, double>> all { m_scores.begin(), m_scores.end() };
    std::sort(all.begin(), all.end(), [](const auto &a, const auto &b){
        return a.second != b.second ? a.second > b.second : a.first->text < b.first->text;
    });

    std::vector<const Emoji*> emojis;

    for (size_t i = 0; i < all.size() && i < MaxFrequent; i++)
        emojis.push_back(all[i].first);

    return emojis;
}

void AKEmojiCatalog::used(const Emoji &emoji) noexcept
{
    reload();

    for (auto &[other, score] : m_scores)
        score *= Decay;

    std::erase_if(m_scores, [](const auto &pair){ return pair.second < Forgotten; });
    m_scores[&emoji] += 1.0;
    store();
}

int AKEmojiCatalog::tone(const Emoji &emoji) const noexcept
{
    const auto it { m_tones.find(&emoji) };
    return it == m_tones.end() ? 0 : it->second;
}

void AKEmojiCatalog::setTone(const Emoji &emoji, int tone) noexcept
{
    if (emoji.tones.empty() || tone == this->tone(emoji))
        return;

    reload();

    if (tone >= 1 && tone <= Tones)
        m_tones[&emoji] = tone;
    else
        m_tones.erase(&emoji);

    store();
}
