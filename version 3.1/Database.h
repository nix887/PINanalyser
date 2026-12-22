#pragma once
#include <afxstr.h>
#include <vector>

struct sqlite3;

struct AppUser
{
    long long userId = 0;
    CString username;
    CString role;
    bool mustChangePassword = false;
};

struct AnalysisResult
{
    CString pin;
    int score = 0;
    CString category;
    CString verdict;
};

struct HistoryRecord
{
    CString createdAt;
    CString username;
    CString pin;
    int score = 0;
    CString verdict;
    CString comment;
};

struct UserListEntry
{
    long long userId = 0;
    CString username;
    CString role;
    CString createdAt;
    bool isActive = true;
};

struct SqlQueryResult
{
    std::vector<CString> columns;
    std::vector<std::vector<CString>> rows;
    bool truncated = false;
    bool changedDatabase = false;
    int affectedRows = 0;
};

struct SqlSchemaColumn
{
    CString name;
    CString type;
    bool notNull = false;
    bool primaryKey = false;
    CString foreignKey;
};

struct SqlSchemaTable
{
    CString name;
    std::vector<SqlSchemaColumn> columns;
};

struct SqlSchemaOverview
{
    std::vector<SqlSchemaTable> tables;
    std::vector<CString> relationships;
};

// Embedded, per-Windows-user database. The database file is created automatically.
class LocalDatabase
{
public:
    LocalDatabase();
    ~LocalDatabase();
    LocalDatabase(const LocalDatabase&) = delete;
    LocalDatabase& operator=(const LocalDatabase&) = delete;

    bool Connect(CString& error);
    void Disconnect();
    bool IsConnected() const;

    bool Authenticate(const CString& username, const CString& password, AppUser& user, CString& error);
    bool RegisterUser(const CString& username, const CString& password, CString& error);
    bool ListUsers(const AppUser& actor, std::vector<UserListEntry>& users, CString& error);
    bool CreateUserAsAdmin(const AppUser& actor, const CString& username,
                           const CString& temporaryPassword, CString& error);
    bool GetSqlSchemaOverview(const AppUser& actor, SqlSchemaOverview& overview, CString& error);
    bool ExecuteAdminQuery(const AppUser& actor, const CString& sql, bool allowChanges,
                           SqlQueryResult& result, bool& confirmationRequired, CString& error);
    bool ChangePassword(const AppUser& user, const CString& newPassword, CString& error);
    bool SaveAnalysisBatch(const AppUser& user, const CString& comment,
                           const std::vector<AnalysisResult>& results, CString& error);
    bool LoadHistory(const AppUser& user, std::vector<HistoryRecord>& records, CString& error);
    bool AddAudit(const AppUser& user, const CString& action, const CString& details, CString& error);

    bool BackupToFile(const CString& backupFile, CString& error);
    bool RestoreFromFile(const CString& backupFile, CString& error);
    static CString GetDatabasePath();
    static CString GetDataDirectory();

private:
    sqlite3* m_db;
    bool InitializeSchema(CString& error);
    bool SeedInitialAdmin(CString& error);
    bool IsAdministrator(const AppUser& actor, CString& error) const;
};
