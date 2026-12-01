#include "pact_locale.h"
#include <algorithm>
#include <array>
#include <unordered_map>
#include <vector>

namespace {
struct Phrase {
    std::string_view english, japanese;
};
constexpr Phrase phrases[] = {
#include "locale_ja.inc"
};
struct Dictionary {
    std::unordered_map<std::string_view, std::string_view> exact;
    std::array<std::vector<const Phrase *>, 128> initial;
    Dictionary() {
        for (auto &p : phrases) {
            exact.emplace(p.english, p.japanese);
            auto first = static_cast<unsigned char>(p.english.front());
            if (first < initial.size())
                initial[first].push_back(&p);
        }
        for (auto &group : initial)
            std::sort(group.begin(), group.end(),
                      [](const Phrase *a, const Phrase *b) { return a->english.size() > b->english.size(); });
    }
};
bool word(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }
} // namespace
std::string localJapanese(std::string_view english) {
    static const Dictionary dictionary;
    std::string key;
    key.reserve(english.size());
    // Native labels occasionally use extra spaces for alignment. Match the
    // same localized phrase whether it is a button, HUD counter or section.
    for (char c : english)
        if (c != ' ' || (!key.empty() && key.back() != ' '))
            key.push_back(c);
    if (!key.empty() && key.back() == ' ')
        key.pop_back();
    if (auto it = dictionary.exact.find(key); it != dictionary.exact.end())
        return std::string(it->second);
    std::string out;
    const std::string_view view = key;
    for (std::size_t i = 0; i < view.size();) {
        auto first = static_cast<unsigned char>(view[i]);
        const Phrase *match = nullptr;
        if (first < dictionary.initial.size() && !(i && word(view[i - 1]) && word(view[i]))) {
            for (auto *candidate : dictionary.initial[first]) {
                auto phrase = candidate->english;
                if (view.substr(i, phrase.size()) != phrase)
                    continue;
                const auto end = i + phrase.size();
                if (end < view.size() && word(phrase.back()) && word(view[end]))
                    continue;
                match = candidate;
                break;
            }
        }
        if (match) {
            out += match->japanese;
            i += match->english.size();
        } else
            out += view[i++];
    }
    return out;
}
