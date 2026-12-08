#include "pch.h"
#include "BackupManager.h"
#include "Database.h"

bool BackupManager::CreateBackup(LocalDatabase& database, const CString& backupFile, CString& error)
{
    return database.BackupToFile(backupFile, error);
}

bool BackupManager::RestoreBackup(LocalDatabase& database, const CString& backupFile, CString& error)
{
    return database.RestoreFromFile(backupFile, error);
}
