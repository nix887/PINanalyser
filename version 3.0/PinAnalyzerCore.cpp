#include "pch.h"
#include "PinAnalyzerCore.h"
#include <algorithm>
#include <cctype>
#include <sstream>
#include <unordered_set>

namespace {
std::string ToAscii(const CString& value)
{
    std::string result;
    result.reserve(static_cast<size_t>(value.GetLength()));
    for (int i = 0; i < value.GetLength(); ++i) result.push_back(static_cast<char>(value[i]));
    return result;
}
}

bool PinAnalyzerCore::ParsePins(const CString& input, int expectedLength, std::vector<CString>& pins, CString& error)
{
    pins.clear();
    CString normalized(input);
    normalized.Replace(L";", L",");
    normalized.Replace(L"\r", L",");
    normalized.Replace(L"\n", L",");
    normalized.Replace(L"\t", L",");
    normalized.Replace(L" ", L",");
    int start = 0;
    while (start < normalized.GetLength()) {
        int comma = normalized.Find(L',', start);
        if (comma < 0) comma = normalized.GetLength();
        CString token = normalized.Mid(start, comma - start);
        token.Trim();
        if (!token.IsEmpty()) {
            if (token.GetLength() != expectedLength) {
                error.Format(L"PIN-код «%s» имеет длину %d, ожидалось %d цифр.", token.GetString(), token.GetLength(), expectedLength);
                return false;
            }
            for (int i = 0; i < token.GetLength(); ++i) {
                if (token[i] < L'0' || token[i] > L'9') {
                    error.Format(L"PIN-код «%s» содержит символы, отличные от цифр.", token.GetString());
                    return false;
                }
            }
            pins.push_back(token);
        }
        start = comma + 1;
    }
    if (pins.empty()) { error = L"Не найдено ни одного PIN-кода."; return false; }
    return true;
}

bool PinAnalyzerCore::IsAllSame(const std::string& s)
{
    return !s.empty() && std::all_of(s.begin() + 1, s.end(), [&](char c) { return c == s[0]; });
}

bool PinAnalyzerCore::IsSequential(const std::string& s)
{
    if (s.size() < 2) return false;
    bool asc = true, desc = true;
    for (size_t i = 1; i < s.size(); ++i) {
        if (s[i] != s[i - 1] + 1) asc = false;
        if (s[i] != s[i - 1] - 1) desc = false;
    }
    return asc || desc;
}

bool PinAnalyzerCore::IsRepeating(const std::string& s)
{
    if (s.size() < 4) return false;
    if (s.size() == 4) {
        if (s[0] == s[1] && s[2] == s[3]) return true;
        if (s[0] == s[2] && s[1] == s[3]) return true;
        if (s[0] == s[3] && s[1] == s[2]) return true;
    }
    if (s.size() == 6) {
        if (s[0] == s[1] && s[2] == s[3] && s[4] == s[5]) return true;
        if (s[0] == s[2] && s[1] == s[3] && s[4] == s[5]) return true;
    }
    int consecutive = 0;
    for (size_t i = 1; i < s.size(); ++i) {
        if (s[i] == s[i - 1]) ++consecutive;
        else consecutive = 0;
        if (consecutive >= 2) return true;
    }
    return false;
}

bool PinAnalyzerCore::IsDate(const std::string& s)
{
    auto two = [&](size_t i) { return (s[i] - '0') * 10 + (s[i + 1] - '0'); };
    if (s.size() == 4) { // MMDD
        const int month = two(0), day = two(2);
        return month >= 1 && month <= 12 && day >= 1 && day <= 31;
    }
    if (s.size() == 6) { // DDMMYY or YYMMDD
        const int dayFirst = two(0), monthFirst = two(2);
        const int monthLast = two(2), dayLast = two(4);
        const bool ddmmyy = dayFirst >= 1 && dayFirst <= 31 && monthFirst >= 1 && monthFirst <= 12;
        const bool yymmdd = monthLast >= 1 && monthLast <= 12 && dayLast >= 1 && dayLast <= 31;
        return ddmmyy || yymmdd;
    }
    return false;
}

bool PinAnalyzerCore::IsKeyboardPattern(const std::string& s)
{
    static const std::unordered_set<std::string> kb4 = { "2580", "0852", "1470", "0369", "1590", "7531", "8642", "9753", "0258" };
    static const std::unordered_set<std::string> kb6 = { "147025", "258014", "14702580", "25801470" };
    if (s.size() == 4) return kb4.count(s) != 0;
    if (s.size() == 6) return kb6.count(s) != 0;
    return false;
}

std::unordered_set<std::string> PinAnalyzerCore::CommonPins(int len)
{
    if (len == 4) return { "1234","1111","0000","1212","7777","1004","2000","4444","2222","6969","9999","1997","2007","1999","1941","2011","2012","2017","2018","2024","2025",
        "3333","5555","6666","1122","1313","8888","4321","2001","1010","1984","2003","2005","2008","1987","1945","2013","2014","2019","2021","2026","2027",
        "2010","2020","2580","1357","2468","1590","6767","5252","4242","2002","2004","2006","2009","1876","1998","2015","2016","2022","2023","2028","2029" };
    return { "123456","111111","123123","000000","123321","654321","666666","121212","232323","343434","454545","565656","676767","787878","898989","909090",
        "112233","555555","222222","333333","444444","777777","888888","999999","010101","101010","000111","111000" };
}

int PinAnalyzerCore::Score(const std::string& pin, int len)
{
    if (pin.length() != static_cast<size_t>(len)) return 0;
    if (CommonPins(len).count(pin)) return 1;
    int score = 10;
    if (IsAllSame(pin)) score -= 6;
    if (IsSequential(pin)) score -= 5;
    if (IsRepeating(pin)) score -= 3;
    if (IsKeyboardPattern(pin)) score -= 3;
    if (IsDate(pin)) score -= 2;
    bool hasEven = false, hasOdd = false;
    for (char c : pin) { int d = c - '0'; if (d % 2 == 0) hasEven = true; else hasOdd = true; }
    if (hasEven && hasOdd) ++score;
    return std::max(1, std::min(10, score));
}

std::wstring PinAnalyzerCore::Verdict(int score, const std::string& pin, int len)
{
    std::wstring text = L"Оценка: " + std::to_wstring(score) + L"/10. ";
    if (score >= 9) text += L"Сложная комбинация.";
    else if (score == 8) text += L"Достаточно хорошая комбинация.";
    else if (score >= 6) text += L"Средняя надёжность; проверьте, нет ли личной закономерности.";
    else {
        text += L"Легко угадываемая комбинация: ";
        std::vector<std::wstring> reasons;
        if (IsAllSame(pin)) reasons.push_back(L"одинаковые цифры");
        if (IsSequential(pin)) reasons.push_back(L"последовательность цифр");
        if (IsRepeating(pin)) reasons.push_back(L"повторяющийся шаблон");
        if (IsKeyboardPattern(pin)) reasons.push_back(L"клавиатурный шаблон");
        if (CommonPins(len).count(pin)) reasons.push_back(L"часто встречающийся PIN");
        if (IsDate(pin)) reasons.push_back(L"похоже на дату");
        if (reasons.empty()) reasons.push_back(L"простая комбинация");
        for (size_t i = 0; i < reasons.size(); ++i) { if (i) text += L", "; text += reasons[i]; }
        text += L".";
    }
    return text;
}

std::vector<AnalysisResult> PinAnalyzerCore::Analyze(const std::vector<CString>& pins, int length)
{
    std::vector<AnalysisResult> results;
    results.reserve(pins.size());
    for (const auto& item : pins) {
        const std::string pin = ToAscii(item);
        AnalysisResult result;
        result.pin = item;
        result.score = Score(pin, length);
        result.category = result.score >= 9 ? L"GOOD" : (result.score >= 6 ? L"MEDIUM" : L"BAD");
        result.verdict = CString(Verdict(result.score, pin, length).c_str());
        results.push_back(result);
    }
    return results;
}
