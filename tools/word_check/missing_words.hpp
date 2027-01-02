#pragma once
// Which words of the two DS screens stay away from the 16:9 picture? A word may stand there in another place, order or
// colour, in another of our fonts, or a little later: it counts as missing only when it stays away for a while.
#include "word_reader.hpp"
#include <cctype>
#include <set>
#include <tuple>

namespace word_check {

struct Word {
    std::string key;  // for comparing: small letters without accents
    std::string line; // the whole line it stands in
    int x = 0, y = 0, right = 0, bottom = 0;
};

// "É" -> "e". Letters that look the same in one font and not in another are made equal too (I, l, 1 and O, 0).
inline std::string plain(const std::string& letter) {
    static const std::map<std::string, std::string> base = [] {
        std::map<std::string, std::string> all;
        const std::pair<const char*, const char*> groups[] = {
            {"a", "ÀÁÂÃÄÅàáâãäå"}, {"c", "Çç"}, {"e", "ÈÉÊËèéêë"}, {"l", "ÌÍÎÏìíîï"}, {"n", "Ññ"},
            {"o", "ÒÓÔÕÖòóôõö"}, {"u", "ÙÚÛÜùúûü"}, {"y", "Ýýÿ"}, {"oe", "Œœ"}, {"ae", "Ææ"}, {"ss", "ß"}};
        for (const auto& [name, letters] : groups) {
            std::string one;
            for (const char* c = letters; *c; ++c) {
                one += *c;
                if ((static_cast<uint8_t>(c[1]) & 0xc0) != 0x80) all[one] = name, one.clear();
            }
        }
        return all;
    }();
    if (letter.size() > 1) {
        const auto found = base.find(letter);
        return found == base.end() ? "" : found->second;
    }
    const char small = static_cast<char>(std::tolower(static_cast<unsigned char>(letter[0])));
    if (small == 'i' || small == '1') return "l";
    if (small == '0') return "o";
    return std::isalnum(static_cast<unsigned char>(small)) ? std::string(1, small) : "";
}

// Single letters say nothing (they are often a part of a picture), single digits do.
inline bool counts(const std::string& key, bool has_digit) { return key.size() > 1 || (key.size() == 1 && has_digit); }

inline std::vector<Word> words_of(const Line& line) {
    std::vector<Word> words;
    Word word;
    bool has_digit = false;
    const auto finish = [&] {
        if (counts(word.key, has_digit)) words.push_back(word);
        word = Word{};
        has_digit = false;
    };
    for (size_t at = 0; at < line.text.size();) {
        size_t next = at + 1;
        while (next < line.text.size() && (static_cast<uint8_t>(line.text[next]) & 0xc0) == 0x80) ++next;
        const std::string letter = line.text.substr(at, next - at), key = plain(letter);
        if (key.empty() && letter != "'") {
            finish();
        } else {
            if (word.key.empty()) {
                word.line = line.text;
                word.x = line.left_of[at], word.y = line.y, word.bottom = line.bottom;
            }
            word.key += key;
            has_digit |= letter.size() == 1 && std::isdigit(static_cast<unsigned char>(letter[0]));
            word.right = next < line.left_of.size() ? line.left_of[next] : line.right;
        }
        at = next;
    }
    finish();
    return words;
}

// 0 and 1 are read as o and l.
inline bool is_number(const std::string& key) { return key.find_first_not_of("ol23456789") == std::string::npos; }

constexpr size_t short_word = 4; // fewer letters must fit exactly, because one wrong letter makes another word of them

// The words of a DS line that are looked for in 16:9. A short word (de, MP) is left out beside a longer one: one letter
// that is not read there would make it "missing", and the longer word already tells whether the line is there.
inline std::vector<Word> words_to_find(const Line& line) {
    std::vector<Word> words = words_of(line);
    const auto is_short = [](const Word& word) { return word.key.size() < short_word && !is_number(word.key); };
    const auto is_long = [](const Word& word) { return word.key.size() >= short_word && !is_number(word.key); };
    if (std::any_of(words.begin(), words.end(), is_long)) {
        words.erase(std::remove_if(words.begin(), words.end(), is_short), words.end());
    }
    return words;
}

// The words of the 16:9 picture, whole and as lines without gaps.
class WideWords {
public:
    void add(const Line& line) {
        std::string joined;
        for (const Word& word : words_of(line)) words.insert(word.key);
        for (const std::string& letter : letters_of(line.text)) joined += plain(letter);
        if (!joined.empty()) lines.insert(joined);
    }
    bool has(const Word& word) const {
        if (words.count(word.key)) return true;
        constexpr int edge = 9; // a word that the edge of the DS screen cuts: its rest is enough
        const bool is_cut = word.x < edge || word.right > 256 - edge;
        const bool must_fit = is_number(word.key) || word.key.size() < short_word;
        const int wrong_letters = must_fit ? 0 : word.key.size() < 8 ? 1 : 2;
        // The narrow digits of a long number are often read in two parts: a part of a number of the window is enough.
        // The price: a missing 2 is not noticed beside a 22.
        const auto holds_number = [&](const std::string& other) { return other.find(word.key) != std::string::npos; };
        if (is_number(word.key) && std::any_of(words.begin(), words.end(), holds_number)) return true;
        for (const std::string& line : lines) {
            if (is_cut && line.find(word.key) != std::string::npos) return true;
            if (wrong_letters && closest(word.key, line) <= wrong_letters) return true;
        }
        return false;
    }

private:
    static std::vector<std::string> letters_of(const std::string& text) {
        std::vector<std::string> letters;
        for (const char c : text) {
            if ((static_cast<uint8_t>(c) & 0xc0) == 0x80 && !letters.empty()) letters.back() += c;
            else letters.push_back(std::string(1, c));
        }
        return letters;
    }
    // The fewest letters that are different, missing or too many when the word is looked for anywhere in the line.
    static int closest(const std::string& word, const std::string& line) {
        std::vector<int> row(line.size() + 1, 0);
        for (size_t i = 1; i <= word.size(); ++i) {
            int diagonal = row[0];
            row[0] = static_cast<int>(i);
            for (size_t j = 1; j <= line.size(); ++j) {
                const int above = row[j];
                row[j] = std::min({above + 1, row[j - 1] + 1, diagonal + (word[i - 1] != line[j - 1])});
                diagonal = above;
            }
        }
        return *std::min_element(row.begin(), row.end());
    }
    std::set<std::string> words, lines;
};

struct Finding {
    Word word;
    int screen = 0; // 0 upper, 1 lower
    long first = 0, last = 0;
};

class Tracker {
    // The same word can label unrelated things. A sliding line keeps its identity.
    using Source = std::tuple<int, std::string, std::string>;
    static Source source(int screen, const Word& word) { return {screen, word.key, word.line}; }

public:
    Tracker(long pictures_until_missing, long pictures_until_gone)
        : settle(pictures_until_missing), forget(pictures_until_gone) {}

    // The words of one moment. Returns the words that have now been away for long enough.
    std::vector<Finding> look(long frame, const std::vector<Word> (&ds)[2], const WideWords& wide) {
        std::vector<Finding> fresh;
        for (int screen = 0; screen < 2; ++screen) {
            for (const Word& word : ds[screen]) see(frame, screen, word, wide.has(word), fresh);
        }
        forget_old(frame);
        return fresh;
    }
    // One word of a DS screen at this moment.
    void see(long frame, int screen, const Word& word, bool is_in_wide, std::vector<Finding>& fresh) {
        const Source id = source(screen, word);
        if (is_in_wide) return end(id);
        Watch& watch = watched[id];
        if (!watch.seen) watch.finding.first = frame, watch.seen = true;
        watch.finding.word = word; // again each time: a menu can slide in
        watch.finding.screen = screen;
        watch.finding.last = frame;
        if (watch.is_missing || frame - watch.finding.first < settle) return;
        watch.is_missing = true;
        fresh.push_back(watch.finding);
    }
    bool is_missing(int screen, const Word& word) const {
        const auto found = watched.find(source(screen, word));
        return found != watched.end() && found->second.is_missing;
    }
    void forget_old(long frame) {
        for (auto it = watched.begin(); it != watched.end();) {
            const auto now = it++;
            if (frame - now->second.finding.last > forget) end(now->first);
        }
    }
    void finish() {
        while (!watched.empty()) end(watched.begin()->first);
    }
    std::vector<Finding> finished; // every word that was missing, with its first and last picture

private:
    struct Watch {
        Finding finding;
        bool seen = false, is_missing = false;
    };
    void end(const Source& id) {
        const auto found = watched.find(id);
        if (found == watched.end()) return;
        if (found->second.is_missing) finished.push_back(found->second.finding);
        watched.erase(found);
    }
    long settle, forget;
    std::map<Source, Watch> watched;
};

} // namespace word_check
