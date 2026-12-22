#include "pch.h"
#include "SqlConsoleDlg.h"
#include "resource.h"

CSqlConsoleDlg::CSqlConsoleDlg(
    LocalDatabase& database, const AppUser& actor, CWnd* parent)
    : CDialogEx(IDD_SQL_CONSOLE_DIALOG, parent),
      m_database(database),
      m_actor(actor)
{
}

void CSqlConsoleDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_SQL_QUERY, m_query);
    DDX_Control(pDX, IDC_SQL_RESULTS, m_results);
    DDX_Control(pDX, IDC_SQL_STATUS, m_status);
    DDX_Control(pDX, IDC_SQL_SCHEMA_TREE, m_schemaTree);
    DDX_Control(pDX, IDC_SQL_RELATIONS, m_relations);
}

BEGIN_MESSAGE_MAP(CSqlConsoleDlg, CDialogEx)
    ON_BN_CLICKED(IDC_SQL_EXECUTE, &CSqlConsoleDlg::OnBnClickedExecute)
    ON_BN_CLICKED(IDC_SQL_SCHEMA_REFRESH, &CSqlConsoleDlg::OnBnClickedRefreshSchema)
    ON_NOTIFY(NM_DBLCLK, IDC_SQL_SCHEMA_TREE, &CSqlConsoleDlg::OnNMDblclkSchemaTree)
END_MESSAGE_MAP()

BOOL CSqlConsoleDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    m_results.SetExtendedStyle(
        m_results.GetExtendedStyle() |
        LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    m_query.LimitText(16000);
    m_status.SetWindowText(
        L"Администратор может выполнять SQL-команды чтения и изменения. "
        L"Команды, меняющие данные, структуру, подключение или транзакцию, требуют подтверждения.");
    m_query.SetWindowText(
        L"SELECT USERNAME, USER_ROLE, CREATED_AT "
        L"FROM APP_USERS ORDER BY USERNAME;");
    LoadSchemaTree();
    return TRUE;
}

void CSqlConsoleDlg::LoadSchemaTree()
{
    m_schemaTree.DeleteAllItems();
    SqlSchemaOverview overview;
    CString error;
    if (!m_database.GetSqlSchemaOverview(m_actor, overview, error)) {
        m_relations.SetWindowText(L"Не удалось загрузить структуру БД: " + error);
        return;
    }

    HTREEITEM root = m_schemaTree.InsertItem(L"Таблицы и представления");
    m_schemaTree.SetItemData(root, 0);
    for (const auto& table : overview.tables) {
        HTREEITEM tableItem = m_schemaTree.InsertItem(table.name, root);
        m_schemaTree.SetItemData(tableItem, 1);
        for (const auto& column : table.columns) {
            CString label = column.name + L" — " +
                (column.type.IsEmpty() ? CString(L"ANY") : column.type);
            if (column.primaryKey) label += L" · PK";
            if (column.notNull) label += L" · NOT NULL";
            if (!column.foreignKey.IsEmpty()) label += L" · " + column.foreignKey;
            HTREEITEM columnItem = m_schemaTree.InsertItem(label, tableItem);
            m_schemaTree.SetItemData(columnItem, 2);
        }
        m_schemaTree.Expand(tableItem, TVE_EXPAND);
    }
    m_schemaTree.Expand(root, TVE_EXPAND);

    CString relations = L"Связи таблиц:\r\n";
    if (overview.relationships.empty()) {
        relations += L"Внешние ключи не объявлены.";
    }
    else {
        for (size_t i = 0; i < overview.relationships.size(); ++i) {
            if (i) relations += L"\r\n";
            relations += overview.relationships[i];
        }
    }
    m_relations.SetWindowText(relations);
}

void CSqlConsoleDlg::ClearResults()
{
    m_results.DeleteAllItems();
    CHeaderCtrl* header = m_results.GetHeaderCtrl();
    if (header) {
        for (int i = header->GetItemCount() - 1; i >= 0; --i)
            m_results.DeleteColumn(i);
    }
}

void CSqlConsoleDlg::OnBnClickedRefreshSchema()
{
    LoadSchemaTree();
}

void CSqlConsoleDlg::OnNMDblclkSchemaTree(NMHDR*, LRESULT* pResult)
{
    InsertSelectedSchemaName();
    if (pResult) *pResult = 0;
}

void CSqlConsoleDlg::InsertSelectedSchemaName()
{
    HTREEITEM selected = m_schemaTree.GetSelectedItem();
    if (!selected || m_schemaTree.GetItemData(selected) == 0) return;

    CString identifier = m_schemaTree.GetItemText(selected);
    const int separator = identifier.Find(L" — ");
    if (separator >= 0) identifier = identifier.Left(separator);
    if (identifier.IsEmpty()) return;

    CString current;
    m_query.GetWindowText(current);
    int start = 0, end = 0;
    m_query.GetSel(start, end);
    current = current.Left(start) + identifier + current.Mid(end);
    m_query.SetWindowText(current);
    const int caret = start + identifier.GetLength();
    m_query.SetSel(caret, caret);
    m_query.SetFocus();
}

void CSqlConsoleDlg::OnBnClickedExecute()
{
    CString sql;
    m_query.GetWindowText(sql);

    SqlQueryResult queryResult;
    CString error;
    bool confirmationRequired = false;
    bool ok = m_database.ExecuteAdminQuery(
        m_actor, sql, false, queryResult, confirmationRequired, error);

    if (!ok && confirmationRequired) {
        const int answer = AfxMessageBox(
            L"Эта SQL-команда изменяет данные или структуру базы данных.\r\n\r\n"
            L"Перед выполнением рекомендуется создать резервную копию.\r\n"
            L"Продолжить выполнение команды?",
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
        if (answer != IDYES) {
            m_status.SetWindowText(L"Выполнение отменено.");
            return;
        }
        ok = m_database.ExecuteAdminQuery(
            m_actor, sql, true, queryResult, confirmationRequired, error);
    }

    if (!ok) {
        ClearResults();
        m_status.SetWindowText(L"Ошибка: " + error);
        AfxMessageBox(error, MB_OK | MB_ICONERROR);
        return;
    }

    ClearResults();
    for (size_t column = 0; column < queryResult.columns.size(); ++column) {
        m_results.InsertColumn(
            static_cast<int>(column), queryResult.columns[column],
            LVCFMT_LEFT, 130);
    }
    for (size_t row = 0; row < queryResult.rows.size(); ++row) {
        for (size_t column = 0; column < queryResult.rows[row].size(); ++column) {
            if (column == 0) {
                m_results.InsertItem(static_cast<int>(row), queryResult.rows[row][column]);
            }
            else {
                m_results.SetItemText(static_cast<int>(row),
                    static_cast<int>(column), queryResult.rows[row][column]);
            }
        }
    }

    CHeaderCtrl* header = m_results.GetHeaderCtrl();
    if (header) {
        for (int column = 0; column < header->GetItemCount(); ++column)
            m_results.SetColumnWidth(column, LVSCW_AUTOSIZE_USEHEADER);
    }

    CString status;
    if (queryResult.changedDatabase) {
        status.Format(L"Команда выполнена. Изменено строк: %d.", queryResult.affectedRows);
        LoadSchemaTree();
    }
    else {
        status.Format(L"Запрос выполнен. Получено строк: %u%s.",
            static_cast<unsigned>(queryResult.rows.size()),
            queryResult.truncated ? L" (показана часть результата)" : L"");
    }
    m_status.SetWindowText(status);
}
