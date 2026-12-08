#include "pch.h"
#include "HistoryDlg.h"
#include "BackupManager.h"
#include "resource.h"
#include <algorithm>

CHistoryDlg::CHistoryDlg(LocalDatabase& database, const AppUser& user, CWnd* parent)
    : CDialogEx(IDD_HISTORY_DIALOG, parent), m_database(database), m_user(user) {}

void CHistoryDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_HISTORY_LIST, m_list);
    DDX_Control(pDX, IDC_HISTORY_USER_FILTER, m_filterUser);
    DDX_Control(pDX, IDC_HISTORY_PIN_FILTER, m_filterPin);
    DDX_Control(pDX, IDC_HISTORY_FROM, m_filterFrom);
    DDX_Control(pDX, IDC_HISTORY_TO, m_filterTo);
    DDX_Control(pDX, IDC_HISTORY_MIN_SCORE, m_filterMinScore);
    DDX_Control(pDX, IDC_HISTORY_MAX_SCORE, m_filterMaxScore);
}

BOOL CHistoryDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    const bool admin = m_user.role.CompareNoCase(L"ADMIN") == 0;
    SetWindowText(admin ? L"Администрирование — журнал анализов" : L"Мои анализы");
    if (!admin) {
        GetDlgItem(IDC_HISTORY_USER_LABEL)->ShowWindow(SW_HIDE);
        m_filterUser.ShowWindow(SW_HIDE);
        GetDlgItem(IDC_HISTORY_BACKUP)->ShowWindow(SW_HIDE);
        GetDlgItem(IDC_HISTORY_RESTORE)->ShowWindow(SW_HIDE);
    }

    m_list.SetExtendedStyle(m_list.GetExtendedStyle() | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    m_list.InsertColumn(0, L"Дата и время", LVCFMT_LEFT, 132);
    m_list.InsertColumn(1, L"Пользователь", LVCFMT_LEFT, 105);
    m_list.InsertColumn(2, L"PIN", LVCFMT_LEFT, 65);
    m_list.InsertColumn(3, L"Оценка", LVCFMT_CENTER, 55);
    m_list.InsertColumn(4, L"Результат", LVCFMT_LEFT, 240);
    m_list.InsertColumn(5, L"Комментарий", LVCFMT_LEFT, 180);
    LoadRecords();
    return TRUE;
}

BEGIN_MESSAGE_MAP(CHistoryDlg, CDialogEx)
    ON_BN_CLICKED(IDC_HISTORY_REFRESH, &CHistoryDlg::OnBnClickedRefresh)
    ON_BN_CLICKED(IDC_HISTORY_EXPORT, &CHistoryDlg::OnBnClickedExport)
    ON_BN_CLICKED(IDC_HISTORY_BACKUP, &CHistoryDlg::OnBnClickedBackup)
    ON_BN_CLICKED(IDC_HISTORY_RESTORE, &CHistoryDlg::OnBnClickedRestore)
    ON_NOTIFY(LVN_COLUMNCLICK, IDC_HISTORY_LIST, &CHistoryDlg::OnLvnColumnclickHistoryList)
END_MESSAGE_MAP()

void CHistoryDlg::LoadRecords()
{
    CString error;
    if (!m_database.LoadHistory(m_user, m_records, error)) {
        AfxMessageBox(error, MB_OK | MB_ICONERROR);
        return;
    }
    m_sortColumn = 0;
    m_sortAscending = false;
    ApplyFilters();
}

void CHistoryDlg::ApplyFilters()
{
    CString userFilter, pinFilter, fromFilter, toFilter, minText, maxText;
    m_filterUser.GetWindowText(userFilter); userFilter.Trim(); userFilter.MakeLower();
    m_filterPin.GetWindowText(pinFilter); pinFilter.Trim();
    m_filterFrom.GetWindowText(fromFilter); fromFilter.Trim();
    m_filterTo.GetWindowText(toFilter); toFilter.Trim();
    m_filterMinScore.GetWindowText(minText); minText.Trim();
    m_filterMaxScore.GetWindowText(maxText); maxText.Trim();
    const int minScore = minText.IsEmpty() ? 1 : _ttoi(minText);
    const int maxScore = maxText.IsEmpty() ? 10 : _ttoi(maxText);

    m_list.DeleteAllItems();
    for (const auto& record : m_records) {
        CString user = record.username; user.MakeLower();
        if (!userFilter.IsEmpty() && user.Find(userFilter) < 0) continue;
        if (!pinFilter.IsEmpty() && record.pin.Find(pinFilter) < 0) continue;
        CString date = record.createdAt;
        if (!fromFilter.IsEmpty() && date.Left(10).Compare(fromFilter) < 0) continue;
        if (!toFilter.IsEmpty() && date.Left(10).Compare(toFilter) > 0) continue;
        if (record.score < minScore || record.score > maxScore) continue;

        const int row = m_list.InsertItem(m_list.GetItemCount(), record.createdAt);
        m_list.SetItemText(row, 1, record.username);
        m_list.SetItemText(row, 2, record.pin);
        CString score; score.Format(L"%d/10", record.score);
        m_list.SetItemText(row, 3, score);
        m_list.SetItemText(row, 4, record.verdict);
        m_list.SetItemText(row, 5, record.comment);
    }
    CString status;
    status.Format(L"Показано %d из %d записей.", m_list.GetItemCount(), static_cast<int>(m_records.size()));
    SetDlgItemText(IDC_HISTORY_STATUS, status);
}

void CHistoryDlg::OnLvnColumnclickHistoryList(NMHDR* pNMHDR, LRESULT* pResult)
{
    const auto* click = reinterpret_cast<const NMLISTVIEW*>(pNMHDR);
    const int column = click->iSubItem;
    if (column == m_sortColumn) m_sortAscending = !m_sortAscending;
    else { m_sortColumn = column; m_sortAscending = true; }

    std::stable_sort(m_records.begin(), m_records.end(), [&](const HistoryRecord& a, const HistoryRecord& b) {
        int compare = 0;
        switch (m_sortColumn) {
        case 0: compare = a.createdAt.Compare(b.createdAt); break;
        case 1: compare = a.username.CompareNoCase(b.username); break;
        case 2: compare = a.pin.Compare(b.pin); break;
        case 3: compare = (a.score > b.score) - (a.score < b.score); break;
        case 4: compare = a.verdict.CompareNoCase(b.verdict); break;
        case 5: compare = a.comment.CompareNoCase(b.comment); break;
        default: break;
        }
        return m_sortAscending ? compare < 0 : compare > 0;
    });
    ApplyFilters();
    *pResult = 0;
}

void CHistoryDlg::OnBnClickedRefresh() { LoadRecords(); }

CString CHistoryDlg::CsvEscape(const CString& value)
{
    CString result = L"\"";
    for (int i = 0; i < value.GetLength(); ++i) {
        if (value[i] == L'"') result += L"\"\"";
        else result.AppendChar(value[i]);
    }
    result += L"\"";
    return result;
}

std::string CHistoryDlg::ToUtf8(const CString& value)
{
    if (value.IsEmpty()) return {};
    int bytes = WideCharToMultiByte(CP_UTF8, 0, value.GetString(), value.GetLength(), nullptr, 0, nullptr, nullptr);
    std::string output(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.GetString(), value.GetLength(), output.data(), bytes, nullptr, nullptr);
    return output;
}

void CHistoryDlg::OnBnClickedExport()
{
    if (m_list.GetItemCount() == 0) { AfxMessageBox(L"Нет строк для экспорта.", MB_OK | MB_ICONINFORMATION); return; }
    CFileDialog dlg(FALSE, L"csv", L"PinAnalyser_history.csv", OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY,
        L"CSV (*.csv)|*.csv|Все файлы (*.*)|*.*||", this);
    if (dlg.DoModal() != IDOK) return;
    CFile file;
    if (!file.Open(dlg.GetPathName(), CFile::modeCreate | CFile::modeWrite | CFile::typeBinary)) {
        AfxMessageBox(L"Не удалось создать CSV-файл.", MB_OK | MB_ICONERROR); return;
    }
    const BYTE bom[] = { 0xEF, 0xBB, 0xBF };
    file.Write(bom, sizeof(bom));
    const std::string header = ToUtf8(L"Дата;Пользователь;PIN;Оценка;Вердикт;Комментарий\r\n");
    file.Write(header.data(), static_cast<UINT>(header.size()));
    for (int i = 0; i < m_list.GetItemCount(); ++i) {
        CString line;
        for (int col = 0; col < 6; ++col) {
            if (col) line += L";";
            line += CsvEscape(m_list.GetItemText(i, col));
        }
        line += L"\r\n";
        const std::string utf8 = ToUtf8(line);
        file.Write(utf8.data(), static_cast<UINT>(utf8.size()));
    }
    file.Close();
    AfxMessageBox(L"CSV-файл сохранён.", MB_OK | MB_ICONINFORMATION);
}

void CHistoryDlg::OnBnClickedBackup()
{
    CFileDialog dlg(FALSE, L"db", L"PinAnalyser_backup.db", OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY,
        L"Резервная копия PinAnalyser (*.db)|*.db|Все файлы (*.*)|*.*||", this);
    if (dlg.DoModal() != IDOK) return;
    CString error;
    if (!BackupManager::CreateBackup(m_database, dlg.GetPathName(), error)) {
        AfxMessageBox(error, MB_OK | MB_ICONERROR); return;
    }
    m_database.AddAudit(m_user, L"DATABASE_BACKUP", dlg.GetPathName(), error);
    AfxMessageBox(L"Резервная копия локальной базы успешно создана.", MB_OK | MB_ICONINFORMATION);
}

void CHistoryDlg::OnBnClickedRestore()
{
    if (AfxMessageBox(L"Восстановление заменит данные приложения данными из выбранного файла. Перед продолжением убедитесь, что у вас есть актуальная резервная копия. Продолжить?",
                      MB_YESNO | MB_ICONWARNING) != IDYES) return;
    CFileDialog dlg(TRUE, L"db", nullptr, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
        L"Резервные копии PinAnalyser (*.db)|*.db|Все файлы (*.*)|*.*||", this);
    if (dlg.DoModal() != IDOK) return;
    CString error;
    if (!BackupManager::RestoreBackup(m_database, dlg.GetPathName(), error)) {
        AfxMessageBox(error, MB_OK | MB_ICONERROR); return;
    }
    m_database.AddAudit(m_user, L"DATABASE_RESTORE", dlg.GetPathName(), error);
    LoadRecords();
    AfxMessageBox(L"Локальная база восстановлена.", MB_OK | MB_ICONINFORMATION);
}
