#pragma once
#include <ctype.h>
#include <stddef.h>

/// Longest text samPhraseLength() returns.
static constexpr size_t kSamMaxPhrase = 60;

/// Length of the next phrase of `text` for ESP8266SAM::Say(): up to a sentence end, else a space, else as much as fits.
/// SAM drops words or loops forever when a text's phonemes overfill its buffers, so callers speak a phrase at a time.
inline size_t samPhraseLength(const char *text)
{
    // SAM stops reading at the first space past 120 phoneme characters
    constexpr unsigned kBudget = 108;
    unsigned cost = 0;
    size_t n = 0, space = 0, sentence = 0;
    for (; text[n]; n++) {
        const unsigned char c = text[n];
        const bool spelled = !isalpha((unsigned char)text[n + 1]) && (n == 0 || !isalpha((unsigned char)text[n - 1]));
        // Digits, symbols and letters on their own are read out as words
        cost += isspace(c) ? 1 : (isalpha(c) && !spelled) ? 2 : 10;
        if (n == kSamMaxPhrase || cost > kBudget)
            break;
        if (!isspace(c))
            continue;
        space = n + 1;
        const char before = n ? text[n - 1] : ' ';
        if (c == '\n' || before == '.' || before == ',' || before == ';' || before == ':' || before == '?' || before == '!')
            sentence = n + 1;
    }
    if (!text[n])
        return n;
    return sentence ? sentence : space ? space : n;
}
