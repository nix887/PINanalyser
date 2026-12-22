#pragma once
#include <afxstr.h>

class PinCipher
{
public:
    // Creates a random per-Windows-user key on first launch and stores it with DPAPI protection.
    static bool Initialize(CString& error);
    static bool HasKey();
    static bool Encrypt(const CString& pin, CString& hexCipher, CString& error);
    static bool Decrypt(const CString& hexCipher, CString& pin, CString& error);
};
