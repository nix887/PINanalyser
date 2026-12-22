#include "pch.h"
#include "PasswordHasher.h"
#include <bcrypt.h>
#include <vector>
#include <cwctype>

#pragma comment(lib, "bcrypt.lib")

namespace {
constexpr ULONG kIterations = 210000;
constexpr ULONG kSaltBytes = 16;
constexpr ULONG kHashBytes = 32;

bool Derive(const CString& password, const BYTE* salt, ULONG saltBytes, ULONG iterations,
            BYTE* output, ULONG outputBytes)
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr,
                                    BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0)
        return false;

    const auto* pw = reinterpret_cast<const BYTE*>(static_cast<LPCWSTR>(password));
    const ULONG pwBytes = static_cast<ULONG>(password.GetLength() * sizeof(wchar_t));
    const NTSTATUS status = BCryptDeriveKeyPBKDF2(algorithm,
        const_cast<PUCHAR>(pw), pwBytes,
        const_cast<PUCHAR>(salt), saltBytes,
        iterations, output, outputBytes, 0);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return status >= 0;
}
}

CString PasswordHasher::ToHex(const BYTE* data, size_t size)
{
    static const wchar_t* digits = L"0123456789abcdef";
    CString result;
    result.Preallocate(static_cast<int>(size * 2));
    for (size_t i = 0; i < size; ++i) {
        result.AppendChar(digits[(data[i] >> 4) & 0x0F]);
        result.AppendChar(digits[data[i] & 0x0F]);
    }
    return result;
}

bool PasswordHasher::FromHex(const CString& text, std::vector<BYTE>& data)
{
    if ((text.GetLength() % 2) != 0) return false;
    data.clear();
    data.reserve(static_cast<size_t>(text.GetLength() / 2));
    auto hex = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        if (c >= L'A' && c <= L'F') return c - L'A' + 10;
        return -1;
    };
    for (int i = 0; i < text.GetLength(); i += 2) {
        int hi = hex(text[i]), lo = hex(text[i + 1]);
        if (hi < 0 || lo < 0) return false;
        data.push_back(static_cast<BYTE>((hi << 4) | lo));
    }
    return true;
}

bool PasswordHasher::Hash(const CString& password, CString& encoded, CString& error)
{
    if (!IsStrongEnough(password)) {
        error = L"Пароль должен содержать минимум 10 символов, включая буквы и цифры.";
        return false;
    }
    BYTE salt[kSaltBytes]{};
    BYTE hash[kHashBytes]{};
    if (BCryptGenRandom(nullptr, salt, sizeof(salt), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
        error = L"Не удалось получить криптографически стойкую случайную соль.";
        return false;
    }
    if (!Derive(password, salt, sizeof(salt), kIterations, hash, sizeof(hash))) {
        error = L"Не удалось вычислить PBKDF2-SHA256.";
        return false;
    }
    encoded.Format(L"PBKDF2-SHA256$%lu$%s$%s", kIterations,
                   ToHex(salt, sizeof(salt)).GetString(), ToHex(hash, sizeof(hash)).GetString());
    return true;
}

bool PasswordHasher::Verify(const CString& password, const CString& encoded)
{
    int p1 = encoded.Find(L'$');
    int p2 = p1 < 0 ? -1 : encoded.Find(L'$', p1 + 1);
    int p3 = p2 < 0 ? -1 : encoded.Find(L'$', p2 + 1);
    if (p1 < 0 || p2 < 0 || p3 < 0 || encoded.Left(p1) != L"PBKDF2-SHA256") return false;

    const ULONG iterations = static_cast<ULONG>(_wtol(encoded.Mid(p1 + 1, p2 - p1 - 1)));
    if (iterations < 10000 || iterations > 2000000) return false;
    std::vector<BYTE> salt, expected;
    if (!FromHex(encoded.Mid(p2 + 1, p3 - p2 - 1), salt) ||
        !FromHex(encoded.Mid(p3 + 1), expected) || salt.size() != kSaltBytes || expected.size() != kHashBytes)
        return false;

    BYTE actual[kHashBytes]{};
    if (!Derive(password, salt.data(), static_cast<ULONG>(salt.size()), iterations, actual, sizeof(actual)))
        return false;

    BYTE diff = 0;
    for (size_t i = 0; i < expected.size(); ++i) diff |= static_cast<BYTE>(expected[i] ^ actual[i]);
    SecureZeroMemory(actual, sizeof(actual));
    return diff == 0;
}

bool PasswordHasher::IsStrongEnough(const CString& password)
{
    if (password.GetLength() < 10 || password.GetLength() > 128) return false;
    bool letter = false, digit = false;
    for (int i = 0; i < password.GetLength(); ++i) {
        letter = letter || iswalpha(password[i]) != 0;
        digit = digit || iswdigit(password[i]) != 0;
    }
    return letter && digit;
}
