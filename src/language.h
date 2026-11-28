#pragma once
#include <windows.h>
#include <string>
#include <string_view>

#ifdef BATTERYSTRIP_LANGUAGE_TEST
// Allows native UI tests and screenshots to exercise both languages on one PC.
inline thread_local int uiLanguageOverrideForTesting = -1;
#endif

inline bool UsesRussian() {
#ifdef BATTERYSTRIP_LANGUAGE_TEST
    if (uiLanguageOverrideForTesting >= 0) return uiLanguageOverrideForTesting == 1;
#endif
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN;
}

inline const wchar_t* Localize(const wchar_t* english, const wchar_t* russian) {
    return UsesRussian() ? russian : english;
}

// Earlier versions stored the displayed label alongside a pin or in a legacy alert key.
// Recognize complete app-generated labels, leaving reported product names as supplied.
inline std::wstring DeviceLabelInLanguage(const std::wstring& saved, bool russian) {
    static constexpr std::wstring_view labels[][2]={
        {L"Mouse",L"Мышь"}, {L"Headphones",L"Наушники"}, {L"Keyboard",L"Клавиатура"},
        {L"Logitech mouse",L"Мышь Logitech"}, {L"Logitech keyboard",L"Клавиатура Logitech"},
        {L"MCHOSE mouse",L"Мышь MCHOSE"}, {L"Attack Shark / AJAZZ keyboard",L"Клавиатура Attack Shark / AJAZZ"}
    };
    std::wstring_view stem=saved;
    const auto sep=stem.rfind(L" · ");
    if (sep!=stem.npos && stem.size()-sep==7 && stem.find_first_not_of(L"0123456789ABCDEF",sep+3)==stem.npos)
        stem=stem.substr(0,sep);
    for (const auto& pair:labels) {
        if (stem==pair[0] || stem==pair[1])
            return std::wstring(pair[russian?1:0])+saved.substr(stem.size());
    }
    return saved;
}
