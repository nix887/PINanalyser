#pragma once
#include <afxstr.h>
#include <vector>

class PasswordHasher
{
public:
    static bool Hash(const CString& password, CString& encoded, CString& error);
    static bool Verify(const CString& password, const CString& encoded);
    static bool IsStrongEnough(const CString& password);

private:
    static CString ToHex(const BYTE* data, size_t size);
    static bool FromHex(const CString& text, std::vector<BYTE>& data);
};
