#pragma once
#include "Database.h"
#include <vector>
#include <unordered_set>
#include <string>

class PinAnalyzerCore
{
public:
    static bool ParsePins(const CString& input, int expectedLength, std::vector<CString>& pins, CString& error);
    static std::vector<AnalysisResult> Analyze(const std::vector<CString>& pins, int length);

private:
    static bool IsAllSame(const std::string& value);
    static bool IsSequential(const std::string& value);
    static bool IsRepeating(const std::string& value);
    static bool IsDate(const std::string& value);
    static bool IsKeyboardPattern(const std::string& value);
    static std::unordered_set<std::string> CommonPins(int length);
    static int Score(const std::string& pin, int length);
    static std::wstring Verdict(int score, const std::string& pin, int length);
};
