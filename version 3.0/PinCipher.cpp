#include "pch.h"
#include "PinCipher.h"
#include <bcrypt.h>
#include <wincrypt.h>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")

namespace {
constexpr ULONG kKeyBytes = 32;
constexpr ULONG kNonceBytes = 12;
constexpr ULONG kTagBytes = 16;
BYTE g_key[kKeyBytes]{};
bool g_loaded = false;

CString KeyFilePath(CString& error)
{
    wchar_t localAppData[32768]{};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, _countof(localAppData));
    if (n == 0 || n >= _countof(localAppData)) {
        error = L"Не удалось определить папку профиля Windows (LOCALAPPDATA).";
        return CString();
    }
    CString folder;
    folder.Format(L"%s\\PinAnalyser", localAppData);
    if (!CreateDirectoryW(folder, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        error.Format(L"Не удалось создать папку %s (ошибка Windows %lu).", folder.GetString(), GetLastError());
        return CString();
    }
    return folder + L"\\pin.key.dpapi";
}

bool ReadAllBytes(const CString& path, std::vector<BYTE>& bytes)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_HIDDEN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 4096) { CloseHandle(file); return false; }
    bytes.resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const BOOL ok = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr);
    CloseHandle(file);
    return ok && read == bytes.size();
}

bool LoadExistingKey(const CString& path, CString& error)
{
    std::vector<BYTE> protectedBytes;
    if (!ReadAllBytes(path, protectedBytes)) {
        error = L"Файл ключа PIN существует, но не удаётся его прочитать. Не удаляйте его: без ключа прежние PIN не расшифровать.";
        return false;
    }
    DATA_BLOB input{ static_cast<DWORD>(protectedBytes.size()), protectedBytes.data() };
    DATA_BLOB output{};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) {
        error = L"Windows не смогла расшифровать ключ PIN (DPAPI). Запустите приложение под тем же Windows-пользователем на том же компьютере, где создавалась база.";
        return false;
    }
    const bool ok = output.cbData == kKeyBytes;
    if (ok) memcpy(g_key, output.pbData, kKeyBytes);
    if (output.pbData) { SecureZeroMemory(output.pbData, output.cbData); LocalFree(output.pbData); }
    if (!ok) error = L"Файл ключа PIN повреждён или имеет неизвестный формат.";
    return ok;
}

bool CreateNewKey(const CString& path, CString& error)
{
    if (BCryptGenRandom(nullptr, g_key, kKeyBytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
        error = L"Не удалось сгенерировать ключ шифрования PIN.";
        return false;
    }
    DATA_BLOB input{ kKeyBytes, g_key };
    DATA_BLOB protectedBlob{};
    if (!CryptProtectData(&input, L"PinAnalyser local PIN key", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &protectedBlob)) {
        SecureZeroMemory(g_key, sizeof(g_key));
        error = L"Windows DPAPI не смогла защитить ключ PIN.";
        return false;
    }
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD winError = GetLastError();
        SecureZeroMemory(protectedBlob.pbData, protectedBlob.cbData);
        LocalFree(protectedBlob.pbData);
        SecureZeroMemory(g_key, sizeof(g_key));
        error.Format(L"Не удалось сохранить новый ключ PIN (ошибка Windows %lu).", winError);
        return false;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(file, protectedBlob.pbData, protectedBlob.cbData, &written, nullptr) && written == protectedBlob.cbData;
    FlushFileBuffers(file);
    CloseHandle(file);
    SecureZeroMemory(protectedBlob.pbData, protectedBlob.cbData);
    LocalFree(protectedBlob.pbData);
    if (!ok) {
        DeleteFileW(path);
        SecureZeroMemory(g_key, sizeof(g_key));
        error = L"Не удалось полностью записать файл ключа PIN.";
        return false;
    }
    return true;
}

CString ToHex(const BYTE* data, size_t size)
{
    static const wchar_t* digits = L"0123456789abcdef";
    CString out;
    out.Preallocate(static_cast<int>(size * 2));
    for (size_t i = 0; i < size; ++i) {
        out.AppendChar(digits[(data[i] >> 4) & 15]);
        out.AppendChar(digits[data[i] & 15]);
    }
    return out;
}

bool FromHex(const CString& text, std::vector<BYTE>& out)
{
    if ((text.GetLength() & 1) != 0) return false;
    auto hex = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') return c - L'0';
        if (c >= L'a' && c <= L'f') return c - L'a' + 10;
        if (c >= L'A' && c <= L'F') return c - L'A' + 10;
        return -1;
    };
    out.clear();
    for (int i = 0; i < text.GetLength(); i += 2) {
        int hi = hex(text[i]), lo = hex(text[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<BYTE>((hi << 4) | lo));
    }
    return true;
}

bool RunGcm(bool encrypt, const BYTE keyBytes[kKeyBytes], const BYTE nonce[kNonceBytes],
            BYTE* input, ULONG inputBytes, BYTE* output, BYTE tag[kTagBytes], CString& error)
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    std::vector<BYTE> keyObject;
    NTSTATUS st = BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0);
    if (st < 0) { error = L"Не удалось открыть AES через Windows CNG."; return false; }
    st = BCryptSetProperty(alg, BCRYPT_CHAINING_MODE,
        reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
        static_cast<ULONG>(sizeof(BCRYPT_CHAIN_MODE_GCM)), 0);
    if (st < 0) { BCryptCloseAlgorithmProvider(alg, 0); error = L"Не удалось включить AES-GCM."; return false; }
    ULONG objectBytes = 0, got = 0;
    st = BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectBytes), sizeof(objectBytes), &got, 0);
    if (st < 0) { BCryptCloseAlgorithmProvider(alg, 0); error = L"Не удалось получить размер ключевого объекта AES."; return false; }
    keyObject.resize(objectBytes);
    st = BCryptGenerateSymmetricKey(alg, &key, keyObject.data(), objectBytes,
                                    const_cast<PUCHAR>(keyBytes), kKeyBytes, 0);
    if (st < 0) { BCryptCloseAlgorithmProvider(alg, 0); error = L"Не удалось создать ключ AES."; return false; }
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth;
    BCRYPT_INIT_AUTH_MODE_INFO(auth);
    auth.pbNonce = const_cast<PUCHAR>(nonce);
    auth.cbNonce = kNonceBytes;
    auth.pbTag = tag;
    auth.cbTag = kTagBytes;
    ULONG written = 0;
    if (encrypt) st = BCryptEncrypt(key, input, inputBytes, &auth, nullptr, 0, output, inputBytes, &written, 0);
    else st = BCryptDecrypt(key, input, inputBytes, &auth, nullptr, 0, output, inputBytes, &written, 0);
    BCryptDestroyKey(key);
    if (!keyObject.empty()) SecureZeroMemory(keyObject.data(), keyObject.size());
    BCryptCloseAlgorithmProvider(alg, 0);
    if (st < 0 || written != inputBytes) {
        error = encrypt ? L"Ошибка шифрования PIN-кода." : L"Не удалось расшифровать PIN-код: ключ неверен или запись повреждена.";
        return false;
    }
    return true;
}
}

bool PinCipher::Initialize(CString& error)
{
    if (g_loaded) return true;
    const CString path = KeyFilePath(error);
    if (path.IsEmpty()) return false;
    const DWORD attributes = GetFileAttributesW(path);
    bool ok = false;
    if (attributes != INVALID_FILE_ATTRIBUTES) ok = LoadExistingKey(path, error);
    else ok = CreateNewKey(path, error);
    if (ok) g_loaded = true;
    return ok;
}

bool PinCipher::HasKey() { return g_loaded; }

bool PinCipher::Encrypt(const CString& pin, CString& hexCipher, CString& error)
{
    if (!g_loaded) { error = L"Ключ приложения не инициализирован. Перезапустите программу."; return false; }
    if (pin.GetLength() != 4 && pin.GetLength() != 6) { error = L"PIN должен состоять из 4 или 6 цифр."; return false; }
    for (int i = 0; i < pin.GetLength(); ++i) if (pin[i] < L'0' || pin[i] > L'9') { error = L"PIN содержит недопустимые символы."; return false; }
    BYTE nonce[kNonceBytes]{}, tag[kTagBytes]{};
    if (BCryptGenRandom(nullptr, nonce, sizeof(nonce), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
        error = L"Не удалось сгенерировать nonce для AES-GCM."; return false;
    }
    std::vector<BYTE> plain(static_cast<size_t>(pin.GetLength()));
    for (int i = 0; i < pin.GetLength(); ++i) plain[i] = static_cast<BYTE>(pin[i]);
    std::vector<BYTE> cipher(plain.size());
    const bool ok = RunGcm(true, g_key, nonce, plain.data(), static_cast<ULONG>(plain.size()), cipher.data(), tag, error);
    SecureZeroMemory(plain.data(), plain.size());
    if (!ok) return false;
    std::vector<BYTE> packed;
    packed.insert(packed.end(), nonce, nonce + sizeof(nonce));
    packed.insert(packed.end(), tag, tag + sizeof(tag));
    packed.insert(packed.end(), cipher.begin(), cipher.end());
    hexCipher = ToHex(packed.data(), packed.size());
    return true;
}

bool PinCipher::Decrypt(const CString& hexCipher, CString& pin, CString& error)
{
    if (!g_loaded) { error = L"Ключ приложения не инициализирован. Запустите программу под тем же Windows-пользователем."; return false; }
    std::vector<BYTE> packed;
    if (!FromHex(hexCipher, packed) || (packed.size() != kNonceBytes + kTagBytes + 4 && packed.size() != kNonceBytes + kTagBytes + 6)) {
        error = L"Неверный формат зашифрованного PIN."; return false;
    }
    BYTE* nonce = packed.data();
    BYTE* tag = packed.data() + kNonceBytes;
    BYTE* cipher = packed.data() + kNonceBytes + kTagBytes;
    const ULONG cipherBytes = static_cast<ULONG>(packed.size() - kNonceBytes - kTagBytes);
    std::vector<BYTE> plain(cipherBytes);
    const bool ok = RunGcm(false, g_key, nonce, cipher, cipherBytes, plain.data(), tag, error);
    if (!ok) return false;
    pin.Empty();
    for (BYTE c : plain) pin.AppendChar(static_cast<wchar_t>(c));
    SecureZeroMemory(plain.data(), plain.size());
    return true;
}
