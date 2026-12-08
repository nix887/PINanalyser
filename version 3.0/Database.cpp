#include "pch.h"
#include "Database.h"
#include "PasswordHasher.h"
#include "PinCipher.h"
#include <winsqlite/winsqlite3.h>
#include <algorithm>
#include <vector>
#include <string>
#include <cwctype>
#include <cstring>
#include <string.h>
#include <utility>

namespace
{
CString SqliteError(sqlite3* db, int rc)
{
    const char* message = db ? sqlite3_errmsg(db) : nullptr;
    if (!message) return L"Ошибка встроенной базы данных (код SQLite " + CString(std::to_wstring(rc).c_str()) + L").";
    const int chars = MultiByteToWideChar(CP_UTF8, 0, message, -1, nullptr, 0);
    if (chars <= 1) return L"Ошибка встроенной базы данных.";
    CString text;
    wchar_t* buffer = text.GetBuffer(chars - 1);
    MultiByteToWideChar(CP_UTF8, 0, message, -1, buffer, chars);
    text.ReleaseBuffer(chars - 1);
    return text;
}

CString NormalizeUsername(const CString& value)
{
    CString normalized(value);
    normalized.Trim();
    normalized.MakeUpper();
    return normalized;
}

bool EnsureDataDirectory(CString& path, CString& error)
{
    wchar_t localAppData[32768]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, _countof(localAppData));
    if (length == 0 || length >= _countof(localAppData)) {
        error = L"Windows не вернула путь LOCALAPPDATA для текущего пользователя.";
        return false;
    }
    path.Format(L"%s\\PinAnalyser", localAppData);
    if (!CreateDirectoryW(path, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        error.Format(L"Не удалось создать папку данных приложения: %s (ошибка Windows %lu).", path.GetString(), GetLastError());
        return false;
    }
    return true;
}

class Statement
{
public:
    Statement(sqlite3* db, const wchar_t* sql) : m_db(db), m_stmt(nullptr), m_rc(SQLITE_ERROR)
    {
        m_rc = sqlite3_prepare16_v2(m_db, sql, -1, &m_stmt, nullptr);
    }
    ~Statement() { if (m_stmt) sqlite3_finalize(m_stmt); }
    bool Valid() const { return m_rc == SQLITE_OK && m_stmt != nullptr; }
    CString Error() const { return SqliteError(m_db, m_rc); }
    bool BindText(int index, const CString& value)
    {
        m_rc = sqlite3_bind_text16(m_stmt, index, value.GetString(), value.GetLength() * sizeof(wchar_t), SQLITE_TRANSIENT);
        return m_rc == SQLITE_OK;
    }
    bool BindInt(int index, int value)
    {
        m_rc = sqlite3_bind_int(m_stmt, index, value);
        return m_rc == SQLITE_OK;
    }
    bool BindInt64(int index, long long value)
    {
        m_rc = sqlite3_bind_int64(m_stmt, index, static_cast<sqlite3_int64>(value));
        return m_rc == SQLITE_OK;
    }
    bool StepRow()
    {
        m_rc = sqlite3_step(m_stmt);
        return m_rc == SQLITE_ROW;
    }
    bool IsDone() const { return m_rc == SQLITE_DONE; }
    bool Execute()
    {
        m_rc = sqlite3_step(m_stmt);
        return m_rc == SQLITE_DONE;
    }
    CString GetText(int column) const
    {
        const void* value = sqlite3_column_text16(m_stmt, column);
        const int bytes = sqlite3_column_bytes16(m_stmt, column);
        if (!value || bytes <= 0) return CString();
        return CString(static_cast<const wchar_t*>(value), bytes / sizeof(wchar_t));
    }
    int GetInt(int column) const { return sqlite3_column_int(m_stmt, column); }
    long long GetInt64(int column) const { return static_cast<long long>(sqlite3_column_int64(m_stmt, column)); }
private:
    sqlite3* m_db;
    sqlite3_stmt* m_stmt;
    int m_rc;
};

bool Exec(sqlite3* db, const char* sql, CString& error)
{
    char* message = nullptr;
    const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &message);
    if (rc == SQLITE_OK) return true;
    if (message) {
        const int chars = MultiByteToWideChar(CP_UTF8, 0, message, -1, nullptr, 0);
        CString text;
        if (chars > 1) {
            wchar_t* buffer = text.GetBuffer(chars - 1);
            MultiByteToWideChar(CP_UTF8, 0, message, -1, buffer, chars);
            text.ReleaseBuffer(chars - 1);
        }
        error = text.IsEmpty() ? SqliteError(db, rc) : text;
        sqlite3_free(message);
    } else error = SqliteError(db, rc);
    return false;
}

bool ValidateUsername(const CString& normalized, CString& error)
{
    if (normalized.GetLength() < 3 || normalized.GetLength() > 64) {
        error = L"Имя пользователя должно содержать от 3 до 64 символов.";
        return false;
    }
    for (int i = 0; i < normalized.GetLength(); ++i) {
        const wchar_t c = normalized[i];
        if (!((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'_' || c == L'.' || c == L'-')) {
            error = L"Имя пользователя: только латинские буквы, цифры, точка, дефис и подчёркивание.";
            return false;
        }
    }
    return true;
}

bool TailContainsOnlySqlTrivia(const wchar_t* tail)
{
    if (!tail) return true;

    const wchar_t* p = tail;
    while (*p) {
        if (std::iswspace(*p) || *p == L';') {
            ++p;
            continue;
        }
        if (p[0] == L'-' && p[1] == L'-') {
            p += 2;
            while (*p && *p != L'\n' && *p != L'\r') ++p;
            continue;
        }
        if (p[0] == L'/' && p[1] == L'*') {
            p += 2;
            while (p[0] && !(p[0] == L'*' && p[1] == L'/')) ++p;
            if (!p[0]) return false;
            p += 2;
            continue;
        }
        return false;
    }
    return true;
}


CString FirstSqlKeyword(const CString& sql)
{
    const wchar_t* p = sql.GetString();
    while (*p) {
        while (*p && (std::iswspace(*p) || *p == L';')) ++p;
        if (p[0] == L'-' && p[1] == L'-') {
            p += 2;
            while (*p && *p != L'\n' && *p != L'\r') ++p;
            continue;
        }
        if (p[0] == L'/' && p[1] == L'*') {
            p += 2;
            while (p[0] && !(p[0] == L'*' && p[1] == L'/')) ++p;
            if (!p[0]) return CString();
            p += 2;
            continue;
        }
        break;
    }

    const wchar_t* start = p;
    while (*p && (std::iswalpha(*p) || *p == L'_')) ++p;
    CString keyword(start, static_cast<int>(p - start));
    keyword.MakeUpper();
    return keyword;
}

bool RequiresSqlConfirmation(sqlite3_stmt* statement, const CString& sql)
{
    if (sqlite3_stmt_readonly(statement) == 0)
        return true;

    // SQLite reports these as read-only because they do not directly write
    // table contents, but they still change connection/transaction state.
    const CString keyword = FirstSqlKeyword(sql);
    return keyword == L"ATTACH" || keyword == L"DETACH" ||
        keyword == L"BEGIN" || keyword == L"COMMIT" || keyword == L"END" ||
        keyword == L"ROLLBACK" || keyword == L"SAVEPOINT" || keyword == L"RELEASE";
}

int SqlQueryProgress(void* deadlinePointer)
{
    const ULONGLONG deadline = *static_cast<const ULONGLONG*>(deadlinePointer);
    return GetTickCount64() > deadline ? 1 : 0;
}

struct SqlProgressGuard
{
    SqlProgressGuard(sqlite3* database, const ULONGLONG* deadline) : db(database)
    {
        sqlite3_progress_handler(db, 10000, SqlQueryProgress,
                                 const_cast<ULONGLONG*>(deadline));
    }
    ~SqlProgressGuard() { sqlite3_progress_handler(db, 0, nullptr, nullptr); }
    sqlite3* db;
};

CString MakeLocalTimestamp()
{
    SYSTEMTIME now{};
    GetLocalTime(&now);
    CString value;
    value.Format(L"%04u-%02u-%02u %02u:%02u:%02u.%03u",
        static_cast<unsigned>(now.wYear),
        static_cast<unsigned>(now.wMonth),
        static_cast<unsigned>(now.wDay),
        static_cast<unsigned>(now.wHour),
        static_cast<unsigned>(now.wMinute),
        static_cast<unsigned>(now.wSecond),
        static_cast<unsigned>(now.wMilliseconds));
    return value;
}

CString QuoteSqlIdentifier(const CString& identifier)
{
    CString quoted = L"\"";
    for (int i = 0; i < identifier.GetLength(); ++i) {
        if (identifier[i] == L'\"') quoted += L"\"\"";
        else quoted.AppendChar(identifier[i]);
    }
    quoted += L"\"";
    return quoted;
}
}

LocalDatabase::LocalDatabase() : m_db(nullptr) {}
LocalDatabase::~LocalDatabase() { Disconnect(); }

CString LocalDatabase::GetDataDirectory()
{
    CString path, error;
    if (!EnsureDataDirectory(path, error)) return CString();
    return path;
}

CString LocalDatabase::GetDatabasePath()
{
    CString directory, error;
    if (!EnsureDataDirectory(directory, error)) return CString();
    return directory + L"\\PinAnalyser.db";
}

bool LocalDatabase::Connect(CString& error)
{
    Disconnect();
    if (!PinCipher::Initialize(error)) return false;

    CString directory;
    if (!EnsureDataDirectory(directory, error)) return false;
    const CString path = directory + L"\\PinAnalyser.db";

    int rc = sqlite3_open16(path.GetString(), &m_db);
    if (rc != SQLITE_OK) {
        error = L"Не удалось открыть локальную базу данных: " + SqliteError(m_db, rc);
        Disconnect();
        return false;
    }
    sqlite3_busy_timeout(m_db, 5000);
    sqlite3_extended_result_codes(m_db, 1);
    if (!Exec(m_db, "PRAGMA foreign_keys=ON; PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA temp_store=MEMORY;", error)) {
        Disconnect();
        return false;
    }
    if (!InitializeSchema(error) || !SeedInitialAdmin(error)) {
        Disconnect();
        return false;
    }
    return true;
}

void LocalDatabase::Disconnect()
{
    if (m_db) {
        sqlite3_wal_checkpoint_v2(m_db, nullptr, SQLITE_CHECKPOINT_TRUNCATE, nullptr, nullptr);
        sqlite3_close(m_db);
        m_db = nullptr;
    }
}

bool LocalDatabase::IsConnected() const { return m_db != nullptr; }

bool LocalDatabase::InitializeSchema(CString& error)
{
    static const char* schema =
        "CREATE TABLE IF NOT EXISTS APP_USERS ("
        " USER_ID INTEGER PRIMARY KEY AUTOINCREMENT,"
        " USERNAME TEXT NOT NULL,"
        " USERNAME_NORMALIZED TEXT NOT NULL UNIQUE COLLATE NOCASE,"
        " PASSWORD_HASH TEXT NOT NULL,"
        " USER_ROLE TEXT NOT NULL CHECK(USER_ROLE IN ('ADMIN','USER')) DEFAULT 'USER',"
        " MUST_CHANGE_PASSWORD INTEGER NOT NULL DEFAULT 0,"
        " IS_ACTIVE INTEGER NOT NULL DEFAULT 1,"
        " CREATED_AT TEXT NOT NULL DEFAULT (datetime('now','localtime')),"
        " LAST_LOGIN_AT TEXT"
        ");"
        "CREATE TABLE IF NOT EXISTS ANALYSIS_BATCH ("
        " BATCH_ID INTEGER PRIMARY KEY AUTOINCREMENT,"
        " USER_ID INTEGER NOT NULL REFERENCES APP_USERS(USER_ID),"
        " CREATED_AT TEXT NOT NULL DEFAULT (datetime('now','localtime')),"
        " COMMENTS TEXT NOT NULL DEFAULT '',"
        " PIN_LENGTH INTEGER NOT NULL CHECK(PIN_LENGTH IN (4,6)),"
        " ITEM_COUNT INTEGER NOT NULL CHECK(ITEM_COUNT > 0)"
        ");"
        "CREATE TABLE IF NOT EXISTS ANALYSIS_RESULT ("
        " RESULT_ID INTEGER PRIMARY KEY AUTOINCREMENT,"
        " BATCH_ID INTEGER NOT NULL REFERENCES ANALYSIS_BATCH(BATCH_ID) ON DELETE CASCADE,"
        " PIN_CIPHER TEXT NOT NULL,"
        " PIN_LENGTH INTEGER NOT NULL CHECK(PIN_LENGTH IN (4,6)),"
        " SCORE INTEGER NOT NULL CHECK(SCORE BETWEEN 1 AND 10),"
        " CATEGORY TEXT NOT NULL,"
        " VERDICT TEXT NOT NULL"
        ");"
        "CREATE TABLE IF NOT EXISTS AUDIT_LOG ("
        " LOG_ID INTEGER PRIMARY KEY AUTOINCREMENT,"
        " USER_ID INTEGER REFERENCES APP_USERS(USER_ID),"
        " EVENT_NAME TEXT NOT NULL,"
        " DETAILS TEXT NOT NULL DEFAULT '',"
        " CREATED_AT TEXT NOT NULL DEFAULT (datetime('now','localtime'))"
        ");"
        "CREATE INDEX IF NOT EXISTS IX_ANALYSIS_BATCH_USER_DATE ON ANALYSIS_BATCH(USER_ID, CREATED_AT);"
        "CREATE INDEX IF NOT EXISTS IX_ANALYSIS_RESULT_BATCH ON ANALYSIS_RESULT(BATCH_ID);"
        "CREATE INDEX IF NOT EXISTS IX_AUDIT_LOG_DATE ON AUDIT_LOG(CREATED_AT);"
        "PRAGMA user_version=1;";
    return Exec(m_db, schema, error);
}

bool LocalDatabase::SeedInitialAdmin(CString& error)
{
    int userCount = 0;
    {
        Statement count(m_db, L"SELECT COUNT(*) FROM APP_USERS");
        if (!count.Valid() || !count.StepRow()) { error = count.Error(); return false; }
        userCount = count.GetInt(0);
    }
    if (userCount > 0) return true;

    CString hash;
    if (!PasswordHasher::Hash(L"administrator1", hash, error)) return false;
    // Do not rely on a DEFAULT clause here: databases created by earlier
    // releases may have CREATED_AT declared NOT NULL without a DEFAULT.
    const CString createdAt = MakeLocalTimestamp();
    Statement insert(m_db,
        L"INSERT INTO APP_USERS "
        L"(USERNAME, USERNAME_NORMALIZED, PASSWORD_HASH, USER_ROLE, MUST_CHANGE_PASSWORD, CREATED_AT) "
        L"VALUES (?, ?, ?, 'ADMIN', 1, ?)");
    if (!insert.Valid() ||
        !insert.BindText(1, L"admin") ||
        !insert.BindText(2, L"ADMIN") ||
        !insert.BindText(3, hash) ||
        !insert.BindText(4, createdAt) ||
        !insert.Execute()) {
        error = insert.Error();
        return false;
    }
    AppUser admin;
    admin.userId = sqlite3_last_insert_rowid(m_db);
    admin.username = L"admin";
    admin.role = L"ADMIN";
    CString ignored;
    AddAudit(admin, L"INITIAL_ADMIN_CREATED", L"Создана локальная база и начальная учётная запись администратора", ignored);
    return true;
}

bool LocalDatabase::Authenticate(const CString& username, const CString& password, AppUser& user, CString& error)
{
    if (!IsConnected()) { error = L"Локальная база данных не открыта."; return false; }
    const CString normalized = NormalizeUsername(username);
    long long id = 0;
    CString storedName, storedHash, role;
    bool mustChange = false;
    {
        Statement stmt(m_db, L"SELECT USER_ID, USERNAME, PASSWORD_HASH, USER_ROLE, MUST_CHANGE_PASSWORD FROM APP_USERS WHERE USERNAME_NORMALIZED=? AND IS_ACTIVE=1");
        if (!stmt.Valid() || !stmt.BindText(1, normalized)) { error = stmt.Error(); return false; }
        if (!stmt.StepRow()) {
            error = stmt.IsDone() ? L"Неверное имя пользователя или пароль." : stmt.Error();
            return false;
        }
        id = stmt.GetInt64(0);
        storedName = stmt.GetText(1);
        storedHash = stmt.GetText(2);
        role = stmt.GetText(3);
        mustChange = stmt.GetInt(4) != 0;
    }
    if (!PasswordHasher::Verify(password, storedHash)) { error = L"Неверное имя пользователя или пароль."; return false; }

    user.userId = id;
    user.username = storedName;
    user.role = role;
    user.mustChangePassword = mustChange;

    {
        Statement update(m_db, L"UPDATE APP_USERS SET LAST_LOGIN_AT=datetime('now','localtime') WHERE USER_ID=?");
        if (update.Valid() && update.BindInt64(1, id) && !update.Execute()) { error = update.Error(); return false; }
    }
    CString ignored;
    AddAudit(user, L"LOGIN", L"Успешный вход", ignored);
    return true;
}

bool LocalDatabase::RegisterUser(const CString& username, const CString& password, CString& error)
{
    if (!IsConnected()) {
        error = L"Локальная база данных не открыта.";
        return false;
    }

    CString trimmedUsername(username);
    trimmedUsername.Trim();
    const CString normalized = NormalizeUsername(trimmedUsername);
    if (!ValidateUsername(normalized, error)) return false;

    CString hash;
    if (!PasswordHasher::Hash(password, hash, error)) return false;

    // Use one transaction for the account and its audit record. This is also
    // compatible with legacy databases where CREATED_AT has no SQL DEFAULT.
    if (!Exec(m_db, "BEGIN IMMEDIATE TRANSACTION;", error)) return false;

    bool lookupSucceeded = false;
    bool loginAlreadyExists = false;
    CString lookupError;
    {
        Statement existing(m_db,
            L"SELECT USER_ID FROM APP_USERS "
            L"WHERE USERNAME_NORMALIZED=? COLLATE NOCASE LIMIT 1");
        if (!existing.Valid() || !existing.BindText(1, normalized)) {
            lookupError = existing.Error();
        }
        else if (existing.StepRow()) {
            lookupSucceeded = true;
            loginAlreadyExists = true;
        }
        else if (existing.IsDone()) {
            lookupSucceeded = true;
        }
        else {
            lookupError = existing.Error();
        }
    }

    if (!lookupSucceeded || loginAlreadyExists) {
        if (loginAlreadyExists)
            error = L"Пользователь с таким именем уже существует.";
        else
            error = lookupError;
        CString ignored;
        Exec(m_db, "ROLLBACK;", ignored);
        return false;
    }

    long long newUserId = 0;
    bool inserted = false;
    int extendedError = SQLITE_OK;
    CString insertError;
    {
        const CString createdAt = MakeLocalTimestamp();
        Statement insert(m_db,
            L"INSERT INTO APP_USERS "
            L"(USERNAME, USERNAME_NORMALIZED, PASSWORD_HASH, USER_ROLE, MUST_CHANGE_PASSWORD, CREATED_AT) "
            L"VALUES (?, ?, ?, 'USER', 0, ?)");
        inserted = insert.Valid() &&
            insert.BindText(1, trimmedUsername) &&
            insert.BindText(2, normalized) &&
            insert.BindText(3, hash) &&
            insert.BindText(4, createdAt) &&
            insert.Execute();
        if (inserted) {
            newUserId = sqlite3_last_insert_rowid(m_db);
        }
        else {
            insertError = insert.Error();
            extendedError = sqlite3_extended_errcode(m_db);
        }
    }

    if (!inserted) {
        if (extendedError == SQLITE_CONSTRAINT_UNIQUE ||
            extendedError == SQLITE_CONSTRAINT_PRIMARYKEY) {
            error = L"Пользователь с таким именем уже существует.";
        }
        else {
            error = insertError;
        }
        CString ignored;
        Exec(m_db, "ROLLBACK;", ignored);
        return false;
    }

    AppUser newUser;
    newUser.userId = newUserId;
    newUser.username = trimmedUsername;
    newUser.role = L"USER";
    if (!AddAudit(newUser, L"USER_REGISTERED", L"Создана обычная учётная запись", error)) {
        CString ignored;
        Exec(m_db, "ROLLBACK;", ignored);
        return false;
    }

    if (!Exec(m_db, "COMMIT;", error)) {
        CString ignored;
        Exec(m_db, "ROLLBACK;", ignored);
        return false;
    }
    return true;
}

bool LocalDatabase::IsAdministrator(const AppUser& actor, CString& error) const
{
    if (!m_db) {
        error = L"Локальная база данных не открыта.";
        return false;
    }
    Statement stmt(m_db, L"SELECT USER_ROLE, IS_ACTIVE FROM APP_USERS WHERE USER_ID=?");
    if (!stmt.Valid() || !stmt.BindInt64(1, actor.userId)) {
        error = stmt.Error();
        return false;
    }
    if (!stmt.StepRow()) {
        error = stmt.IsDone()
            ? L"Учётная запись не найдена. Повторно войдите в программу."
            : stmt.Error();
        return false;
    }
    const CString role = stmt.GetText(0);
    const bool active = stmt.GetInt(1) != 0;
    if (!active || role.CompareNoCase(L"ADMIN") != 0) {
        error = L"Операция доступна только активному администратору.";
        return false;
    }
    return true;
}

bool LocalDatabase::ListUsers(const AppUser& actor, std::vector<UserListEntry>& users, CString& error)
{
    users.clear();
    if (!IsAdministrator(actor, error)) return false;

    Statement stmt(m_db,
        L"SELECT USER_ID, USERNAME, USER_ROLE, CREATED_AT, IS_ACTIVE "
        L"FROM APP_USERS ORDER BY USER_ROLE, USERNAME COLLATE NOCASE");
    if (!stmt.Valid()) {
        error = stmt.Error();
        return false;
    }

    while (stmt.StepRow()) {
        UserListEntry entry;
        entry.userId = stmt.GetInt64(0);
        entry.username = stmt.GetText(1);
        entry.role = stmt.GetText(2);
        entry.createdAt = stmt.GetText(3);
        entry.isActive = stmt.GetInt(4) != 0;
        users.push_back(entry);
    }
    if (!stmt.IsDone()) {
        error = stmt.Error();
        users.clear();
        return false;
    }
    return true;
}

bool LocalDatabase::CreateUserAsAdmin(const AppUser& actor, const CString& username,
                                      const CString& temporaryPassword, CString& error)
{
    if (!IsAdministrator(actor, error)) return false;

    CString trimmedUsername(username);
    trimmedUsername.Trim();
    const CString normalized = NormalizeUsername(trimmedUsername);
    if (!ValidateUsername(normalized, error)) return false;

    CString passwordHash;
    if (!PasswordHasher::Hash(temporaryPassword, passwordHash, error)) return false;

    // Serialize the duplicate check and INSERT so another writer cannot create
    // the same normalized login between the two operations.
    if (!Exec(m_db, "BEGIN IMMEDIATE TRANSACTION;", error)) return false;

    bool lookupSucceeded = false;
    bool loginAlreadyExists = false;
    CString lookupError;
    {
        Statement existing(m_db,
            L"SELECT USER_ID FROM APP_USERS WHERE USERNAME_NORMALIZED=? COLLATE NOCASE LIMIT 1");
        if (!existing.Valid() || !existing.BindText(1, normalized)) {
            lookupError = existing.Error();
        }
        else if (existing.StepRow()) {
            loginAlreadyExists = true;
            lookupSucceeded = true;
        }
        else if (existing.IsDone()) {
            lookupSucceeded = true;
        }
        else {
            lookupError = existing.Error();
        }
    }

    if (!lookupSucceeded || loginAlreadyExists) {
        if (loginAlreadyExists) {
            error.Format(L"Пользователь «%s» уже существует. Выберите другой логин.",
                trimmedUsername.GetString());
        }
        else {
            error = lookupError;
        }
        CString ignored;
        Exec(m_db, "ROLLBACK;", ignored);
        return false;
    }

    bool inserted = false;
    bool stepAttempted = false;
    int extendedError = SQLITE_OK;
    CString insertError;
    {
        Statement insert(m_db,
            L"INSERT INTO APP_USERS "
            L"(USERNAME, USERNAME_NORMALIZED, PASSWORD_HASH, USER_ROLE, "
            L"MUST_CHANGE_PASSWORD, CREATED_AT) "
            L"VALUES (?, ?, ?, 'USER', 1, ?)");
        const CString createdAt = MakeLocalTimestamp();
        const bool bound = insert.Valid() &&
            insert.BindText(1, trimmedUsername) &&
            insert.BindText(2, normalized) &&
            insert.BindText(3, passwordHash) &&
            insert.BindText(4, createdAt);
        if (bound) {
            stepAttempted = true;
            inserted = insert.Execute();
        }
        if (!inserted) {
            insertError = insert.Error();
            if (stepAttempted)
                extendedError = sqlite3_extended_errcode(m_db);
        }
    }

    if (!inserted) {
        if (extendedError == SQLITE_CONSTRAINT_UNIQUE ||
            extendedError == SQLITE_CONSTRAINT_PRIMARYKEY) {
            error.Format(L"Пользователь «%s» уже существует. Выберите другой логин.",
                trimmedUsername.GetString());
        }
        else {
            error = insertError;
        }
        CString ignored;
        Exec(m_db, "ROLLBACK;", ignored);
        return false;
    }

    CString details;
    details.Format(L"Администратор создал пользователя: %s", trimmedUsername.GetString());
    if (!AddAudit(actor, L"ADMIN_CREATED_USER", details, error)) {
        CString ignored;
        Exec(m_db, "ROLLBACK;", ignored);
        return false;
    }

    if (!Exec(m_db, "COMMIT;", error)) {
        CString ignored;
        Exec(m_db, "ROLLBACK;", ignored);
        return false;
    }
    return true;
}

bool LocalDatabase::GetSqlSchemaOverview(const AppUser& actor,
                                         SqlSchemaOverview& overview,
                                         CString& error)
{
    overview = SqlSchemaOverview{};
    if (!IsAdministrator(actor, error)) return false;

    Statement tables(m_db,
        L"SELECT name FROM sqlite_master "
        L"WHERE type IN ('table','view') AND name NOT LIKE 'sqlite_%' "
        L"ORDER BY CASE type WHEN 'table' THEN 0 ELSE 1 END, name COLLATE NOCASE");
    if (!tables.Valid()) {
        error = tables.Error();
        return false;
    }

    while (tables.StepRow()) {
        SqlSchemaTable table;
        table.name = tables.GetText(0);
        const CString quotedName = QuoteSqlIdentifier(table.name);

        CString pragmaColumns = L"PRAGMA table_info(" + quotedName + L")";
        Statement columns(m_db, pragmaColumns.GetString());
        if (!columns.Valid()) {
            error = columns.Error();
            return false;
        }
        while (columns.StepRow()) {
            SqlSchemaColumn column;
            column.name = columns.GetText(1);
            column.type = columns.GetText(2);
            column.notNull = columns.GetInt(3) != 0;
            column.primaryKey = columns.GetInt(5) != 0;
            table.columns.push_back(column);
        }
        if (!columns.IsDone()) {
            error = columns.Error();
            return false;
        }

        CString pragmaForeignKeys = L"PRAGMA foreign_key_list(" + quotedName + L")";
        Statement foreignKeys(m_db, pragmaForeignKeys.GetString());
        if (!foreignKeys.Valid()) {
            error = foreignKeys.Error();
            return false;
        }
        while (foreignKeys.StepRow()) {
            const CString referencedTable = foreignKeys.GetText(2);
            const CString fromColumn = foreignKeys.GetText(3);
            const CString toColumn = foreignKeys.GetText(4);
            CString relation;
            relation.Format(L"%s.%s → %s.%s",
                table.name.GetString(), fromColumn.GetString(),
                referencedTable.GetString(), toColumn.GetString());
            overview.relationships.push_back(relation);

            for (auto& column : table.columns) {
                if (column.name.CompareNoCase(fromColumn) == 0) {
                    column.foreignKey.Format(L"FK → %s.%s",
                        referencedTable.GetString(), toColumn.GetString());
                }
            }
        }
        if (!foreignKeys.IsDone()) {
            error = foreignKeys.Error();
            return false;
        }

        overview.tables.push_back(std::move(table));
    }
    if (!tables.IsDone()) {
        error = tables.Error();
        overview = SqlSchemaOverview{};
        return false;
    }

    if (overview.tables.empty()) {
        error = L"В базе данных пока нет пользовательских таблиц.";
        return false;
    }
    return true;
}

bool LocalDatabase::ExecuteAdminQuery(const AppUser& actor, const CString& sql,
                                      bool allowChanges, SqlQueryResult& result,
                                      bool& confirmationRequired, CString& error)
{
    result = SqlQueryResult{};
    confirmationRequired = false;
    if (!IsAdministrator(actor, error)) return false;

    CString query(sql);
    query.Trim();
    if (query.IsEmpty()) {
        error = L"Введите SQL-команду.";
        return false;
    }
    if (query.GetLength() > 16000) {
        error = L"Команда слишком длинная. Максимальная длина — 16000 символов.";
        return false;
    }

    sqlite3_stmt* statement = nullptr;
    const void* tail = nullptr;
    const int byteCount = query.GetLength() * static_cast<int>(sizeof(wchar_t));
    int rc = sqlite3_prepare16_v2(
        m_db, query.GetString(), byteCount, &statement, &tail);

    if (rc != SQLITE_OK || !statement) {
        error = (rc == SQLITE_OK && !statement)
            ? CString(L"В поле нет SQL-команды (возможно, введён только комментарий).")
            : SqliteError(m_db, rc);
        if (statement) sqlite3_finalize(statement);
        return false;
    }

    if (!TailContainsOnlySqlTrivia(static_cast<const wchar_t*>(tail))) {
        sqlite3_finalize(statement);
        error = L"Выполняйте по одной SQL-команде за раз. Разделите несколько команд на отдельные запуски.";
        return false;
    }

    if (sqlite3_bind_parameter_count(statement) != 0) {
        sqlite3_finalize(statement);
        error = L"В SQL-консоли нельзя использовать параметры ? — укажите значения непосредственно в команде.";
        return false;
    }

    const bool readOnly = sqlite3_stmt_readonly(statement) != 0;
    const bool confirmationNeeded = RequiresSqlConfirmation(statement, query);
    if (confirmationNeeded && !allowChanges) {
        sqlite3_finalize(statement);
        confirmationRequired = true;
        return false;
    }

    result.changedDatabase = !readOnly;
    const int columnCount = sqlite3_column_count(statement);
    if (columnCount > 40) {
        sqlite3_finalize(statement);
        error = L"Запрос возвращает слишком много столбцов (максимум 40).";
        return false;
    }

    for (int c = 0; c < columnCount; ++c) {
        const void* name = sqlite3_column_name16(statement, c);
        result.columns.emplace_back(
            name ? reinterpret_cast<LPCWSTR>(name) : L"");
    }

    const int totalChangesBefore = sqlite3_total_changes(m_db);
    const ULONGLONG deadline = GetTickCount64() + 10000;
    SqlProgressGuard progress(m_db, &deadline);
    size_t totalResultChars = 0;
    constexpr size_t kMaxResultChars = 1000000;
    constexpr int kMaxCellChars = 512;
    int rowCount = 0;

    while ((rc = sqlite3_step(statement)) == SQLITE_ROW) {
        // Always step through the full statement. This matters for write
        // statements with RETURNING: stopping early can leave their execution
        // unfinished. Only the displayed result is capped.
        if (result.truncated || rowCount >= 1000) {
            result.truncated = true;
            continue;
        }

        std::vector<CString> row;
        row.reserve(static_cast<size_t>(columnCount));
        bool outputLimitReached = false;

        for (int c = 0; c < columnCount; ++c) {
            const int type = sqlite3_column_type(statement, c);
            CString value;
            if (type == SQLITE_NULL) {
                value = L"NULL";
            }
            else if (type == SQLITE_BLOB) {
                value.Format(L"[BLOB: %d байт]", sqlite3_column_bytes(statement, c));
            }
            else {
                const void* textValue = sqlite3_column_text16(statement, c);
                const int bytes = sqlite3_column_bytes16(statement, c);
                if (textValue && bytes > 0) {
                    value.SetString(
                        reinterpret_cast<LPCWSTR>(textValue),
                        bytes / static_cast<int>(sizeof(wchar_t)));
                }
                if (value.GetLength() > kMaxCellChars)
                    value = value.Left(kMaxCellChars) + L"…";
            }

            const size_t valueChars = static_cast<size_t>(value.GetLength());
            if (totalResultChars + valueChars > kMaxResultChars) {
                outputLimitReached = true;
                break;
            }
            totalResultChars += valueChars;
            row.push_back(value);
        }

        if (outputLimitReached) {
            result.truncated = true;
            continue;
        }

        result.rows.push_back(std::move(row));
        ++rowCount;
    }

    sqlite3_finalize(statement);

    if (rc != SQLITE_DONE && !result.truncated) {
        error = SqliteError(m_db, rc);
        result = SqlQueryResult{};
        return false;
    }

    result.affectedRows = result.changedDatabase
        ? (sqlite3_total_changes(m_db) - totalChangesBefore)
        : 0;

    CString details;
    details.Format(L"Администратор выполнил SQL-команду (%s); строк результата: %d; изменено строк: %d",
        result.changedDatabase ? L"изменение" : L"чтение",
        rowCount, result.affectedRows);
    CString auditError;
    AddAudit(actor, L"ADMIN_SQL_EXECUTED", details, auditError);
    return true;
}

bool LocalDatabase::ChangePassword(const AppUser& user, const CString& newPassword, CString& error)
{
    CString hash;
    if (!PasswordHasher::Hash(newPassword, hash, error)) return false;
    {
        Statement update(m_db, L"UPDATE APP_USERS SET PASSWORD_HASH=?, MUST_CHANGE_PASSWORD=0 WHERE USER_ID=?");
        if (!update.Valid() || !update.BindText(1, hash) || !update.BindInt64(2, user.userId) || !update.Execute()) {
            error = update.Error(); return false;
        }
    }
    CString ignored;
    AddAudit(user, L"PASSWORD_CHANGED", L"Пароль изменён", ignored);
    return true;
}

bool LocalDatabase::SaveAnalysisBatch(const AppUser& user, const CString& comment,
                                      const std::vector<AnalysisResult>& results, CString& error)
{
    if (!IsConnected()) { error = L"Локальная база данных не открыта."; return false; }
    if (results.empty()) { error = L"Нет результатов для записи."; return false; }
    if (!Exec(m_db, "BEGIN IMMEDIATE TRANSACTION;", error)) return false;

    long long batchId = 0;
    bool batchInserted = false;
    CString batchError;
    {
        Statement batch(m_db,
            L"INSERT INTO ANALYSIS_BATCH "
            L"(USER_ID, COMMENTS, PIN_LENGTH, ITEM_COUNT, CREATED_AT) "
            L"VALUES (?, ?, ?, ?, ?)");
        const CString createdAt = MakeLocalTimestamp();
        batchInserted = batch.Valid() &&
            batch.BindInt64(1, user.userId) &&
            batch.BindText(2, comment) &&
            batch.BindInt(3, results.front().pin.GetLength()) &&
            batch.BindInt(4, static_cast<int>(results.size())) &&
            batch.BindText(5, createdAt) &&
            batch.Execute();
        if (batchInserted)
            batchId = sqlite3_last_insert_rowid(m_db);
        else
            batchError = batch.Error();
    }

    if (!batchInserted) {
        error = batchError;
        CString ignored;
        Exec(m_db, "ROLLBACK;", ignored);
        return false;
    }

    for (const auto& result : results) {
        CString encrypted;
        if (!PinCipher::Encrypt(result.pin, encrypted, error)) {
            CString ignored;
            Exec(m_db, "ROLLBACK;", ignored);
            return false;
        }

        bool rowInserted = false;
        CString rowError;
        {
            Statement row(m_db,
                L"INSERT INTO ANALYSIS_RESULT "
                L"(BATCH_ID, PIN_CIPHER, PIN_LENGTH, SCORE, CATEGORY, VERDICT) "
                L"VALUES (?, ?, ?, ?, ?, ?)");
            rowInserted = row.Valid() &&
                row.BindInt64(1, batchId) &&
                row.BindText(2, encrypted) &&
                row.BindInt(3, result.pin.GetLength()) &&
                row.BindInt(4, result.score) &&
                row.BindText(5, result.category) &&
                row.BindText(6, result.verdict) &&
                row.Execute();
            if (!rowInserted)
                rowError = row.Error();
        }

        if (!rowInserted) {
            error = rowError;
            CString ignored;
            Exec(m_db, "ROLLBACK;", ignored);
            return false;
        }
    }

    if (!Exec(m_db, "COMMIT;", error)) {
        CString ignored;
        Exec(m_db, "ROLLBACK;", ignored);
        return false;
    }

    CString details;
    details.Format(L"Пакет %lld, записей: %u", batchId,
        static_cast<unsigned>(results.size()));
    CString ignored;
    AddAudit(user, L"ANALYSIS_SAVED", details, ignored);
    return true;
}

bool LocalDatabase::LoadHistory(const AppUser& user, std::vector<HistoryRecord>& records, CString& error)
{
    records.clear();
    if (!IsConnected()) { error = L"Локальная база данных не открыта."; return false; }
    const bool isAdmin = user.role.CompareNoCase(L"ADMIN") == 0;
    Statement stmt(m_db, isAdmin
        ? L"SELECT B.CREATED_AT, U.USERNAME, R.PIN_CIPHER, R.SCORE, R.VERDICT, B.COMMENTS FROM ANALYSIS_BATCH B JOIN APP_USERS U ON U.USER_ID=B.USER_ID JOIN ANALYSIS_RESULT R ON R.BATCH_ID=B.BATCH_ID ORDER BY B.CREATED_AT DESC, R.RESULT_ID DESC"
        : L"SELECT B.CREATED_AT, U.USERNAME, R.PIN_CIPHER, R.SCORE, R.VERDICT, B.COMMENTS FROM ANALYSIS_BATCH B JOIN APP_USERS U ON U.USER_ID=B.USER_ID JOIN ANALYSIS_RESULT R ON R.BATCH_ID=B.BATCH_ID WHERE B.USER_ID=? ORDER BY B.CREATED_AT DESC, R.RESULT_ID DESC");
    if (!stmt.Valid()) { error = stmt.Error(); return false; }
    if (!isAdmin && !stmt.BindInt64(1, user.userId)) { error = stmt.Error(); return false; }
    while (stmt.StepRow()) {
        HistoryRecord item;
        item.createdAt = stmt.GetText(0);
        item.username = stmt.GetText(1);
        const CString cipher = stmt.GetText(2);
        item.score = stmt.GetInt(3);
        item.verdict = stmt.GetText(4);
        item.comment = stmt.GetText(5);
        CString decryptError;
        if (!PinCipher::Decrypt(cipher, item.pin, decryptError)) item.pin = L"[ошибка ключа]";
        records.push_back(item);
    }
    if (!stmt.IsDone()) { error = stmt.Error(); records.clear(); return false; }
    return true;
}

bool LocalDatabase::AddAudit(const AppUser& user, const CString& action, const CString& details, CString& error)
{
    if (!IsConnected()) {
        error = L"Локальная база данных не открыта.";
        return false;
    }

    // Explicit timestamp is required for databases created by earlier builds
    // whose AUDIT_LOG.CREATED_AT column has NOT NULL but no DEFAULT clause.
    const CString createdAt = MakeLocalTimestamp();
    Statement stmt(m_db,
        L"INSERT INTO AUDIT_LOG (USER_ID, EVENT_NAME, DETAILS, CREATED_AT) "
        L"VALUES (?, ?, ?, ?)");
    if (!stmt.Valid() ||
        !stmt.BindInt64(1, user.userId) ||
        !stmt.BindText(2, action) ||
        !stmt.BindText(3, details) ||
        !stmt.BindText(4, createdAt) ||
        !stmt.Execute()) {
        error = stmt.Error();
        return false;
    }
    return true;
}

bool LocalDatabase::BackupToFile(const CString& backupFile, CString& error)
{
    if (!m_db) { error = L"База данных не открыта."; return false; }
    if (backupFile.IsEmpty()) { error = L"Не выбран файл резервной копии."; return false; }
    sqlite3_wal_checkpoint_v2(m_db, nullptr, SQLITE_CHECKPOINT_FULL, nullptr, nullptr);
    sqlite3* destination = nullptr;
    int rc = sqlite3_open16(backupFile.GetString(), &destination);
    if (rc != SQLITE_OK) {
        error = L"Не удалось создать файл резервной копии: " + SqliteError(destination, rc);
        if (destination) sqlite3_close(destination);
        return false;
    }
    sqlite3_backup* backup = sqlite3_backup_init(destination, "main", m_db, "main");
    if (!backup) {
        error = L"Не удалось начать резервное копирование: " + SqliteError(destination, sqlite3_errcode(destination));
        sqlite3_close(destination);
        return false;
    }
    rc = sqlite3_backup_step(backup, -1);
    const int finishRc = sqlite3_backup_finish(backup);
    if ((rc != SQLITE_DONE && rc != SQLITE_OK) || finishRc != SQLITE_OK) {
        error = L"Ошибка резервного копирования: " + SqliteError(destination, finishRc != SQLITE_OK ? finishRc : rc);
        sqlite3_close(destination);
        return false;
    }
    sqlite3_close(destination);
    return true;
}

bool LocalDatabase::RestoreFromFile(const CString& backupFile, CString& error)
{
    if (!m_db) { error = L"База данных не открыта."; return false; }
    if (backupFile.IsEmpty()) { error = L"Не выбран файл резервной копии."; return false; }
    sqlite3* source = nullptr;
    int rc = sqlite3_open16(backupFile.GetString(), &source);
    if (rc != SQLITE_OK) {
        error = L"Не удалось открыть файл резервной копии: " + SqliteError(source, rc);
        if (source) sqlite3_close(source);
        return false;
    }
    bool isPinAnalyserBackup = false;
    {
        Statement check(source, L"SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='APP_USERS'");
        isPinAnalyserBackup = check.Valid() && check.StepRow() && check.GetInt(0) == 1;
    }
    if (!isPinAnalyserBackup) {
        error = L"Выбранный файл не похож на резервную копию PinAnalyser.";
        sqlite3_close(source);
        return false;
    }
    sqlite3_backup* backup = sqlite3_backup_init(m_db, "main", source, "main");
    if (!backup) {
        error = L"Не удалось начать восстановление: " + SqliteError(m_db, sqlite3_errcode(m_db));
        sqlite3_close(source);
        return false;
    }
    rc = sqlite3_backup_step(backup, -1);
    const int finishRc = sqlite3_backup_finish(backup);
    sqlite3_close(source);
    if ((rc != SQLITE_DONE && rc != SQLITE_OK) || finishRc != SQLITE_OK) {
        error = L"Ошибка восстановления: " + SqliteError(m_db, finishRc != SQLITE_OK ? finishRc : rc);
        return false;
    }
    return true;
}
