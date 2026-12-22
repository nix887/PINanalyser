#pragma once
#include <afxstr.h>
class LocalDatabase;

class BackupManager
{
public:
    static bool CreateBackup(LocalDatabase& database, const CString& backupFile, CString& error);
    static bool RestoreBackup(LocalDatabase& database, const CString& backupFile, CString& error);
};
