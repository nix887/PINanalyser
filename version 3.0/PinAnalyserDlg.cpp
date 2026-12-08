#include "pch.h"
#include "framework.h"
#include "PinAnalyser.h"
#include "PinAnalyserDlg.h"
#include "PinAnalyzerCore.h"
#include "HistoryDlg.h"
#include "ManageUsersDlg.h"
#include "SqlConsoleDlg.h"
#include "afxdialogex.h"
#include <fstream>
#include <string>
#include <vector>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

CPinAnalyzerDlg::CPinAnalyzerDlg(LocalDatabase& database, const AppUser& user, CWnd* pParent)
    : CDialogEx(IDD_PINANALYSER_DIALOG, pParent), m_database(database), m_user(user) {}

void CPinAnalyzerDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_EDIT_PIN, m_editPin);
    DDX_Control(pDX, IDC_EDIT_COMMENT, m_editComment);
    DDX_Control(pDX, IDC_LIST_GOOD, m_listGood);
    DDX_Control(pDX, IDC_LIST_MEDIUM, m_listMedium);
    DDX_Control(pDX, IDC_LIST_BAD, m_listBad);
}

BOOL CPinAnalyzerDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    CheckRadioButton(IDC_RADIO_4, IDC_RADIO_6, IDC_RADIO_4);
    CString session;
    session.Format(L"Пользователь: %s (%s)", m_user.username.GetString(), m_user.role.GetString());
    SetDlgItemText(IDC_SESSION_INFO, session);
    const bool isAdmin = m_user.role.CompareNoCase(L"ADMIN") == 0;
    GetDlgItem(IDC_BTN_MANAGE_USERS)->ShowWindow(isAdmin ? SW_SHOW : SW_HIDE);
    GetDlgItem(IDC_BTN_SQL_CONSOLE)->ShowWindow(isAdmin ? SW_SHOW : SW_HIDE);
    return TRUE;
}

BEGIN_MESSAGE_MAP(CPinAnalyzerDlg, CDialogEx)
    ON_BN_CLICKED(IDC_BTN_LOAD, &CPinAnalyzerDlg::OnBnClickedBtnLoad)
    ON_BN_CLICKED(IDC_BTN_ANALYZE, &CPinAnalyzerDlg::OnBnClickedBtnAnalyze)
    ON_BN_CLICKED(IDC_BTN_SAVE, &CPinAnalyzerDlg::OnBnClickedBtnSave)
    ON_BN_CLICKED(IDC_BTN_HISTORY, &CPinAnalyzerDlg::OnBnClickedHistory)
    ON_BN_CLICKED(IDC_BTN_MANAGE_USERS, &CPinAnalyzerDlg::OnBnClickedManageUsers)
    ON_BN_CLICKED(IDC_BTN_SQL_CONSOLE, &CPinAnalyzerDlg::OnBnClickedSqlConsole)
END_MESSAGE_MAP()

void CPinAnalyzerDlg::OnBnClickedBtnLoad()
{
    CFileDialog dlg(TRUE, L"txt", nullptr, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST,
        L"Текстовые файлы (*.txt)|*.txt|Все файлы (*.*)|*.*||", this);
    if (dlg.DoModal() != IDOK) return;
    CFile file;
    if (!file.Open(dlg.GetPathName(), CFile::modeRead | CFile::typeBinary)) {
        AfxMessageBox(L"Не удалось открыть файл.", MB_OK | MB_ICONERROR); return;
    }
    ULONGLONG size = file.GetLength();
    if (size > 1024ULL * 1024ULL) { file.Close(); AfxMessageBox(L"Файл превышает 1 МБ.", MB_OK | MB_ICONWARNING); return; }
    std::string bytes(static_cast<size_t>(size), '\0');
    if (size) file.Read(bytes.data(), static_cast<UINT>(size));
    file.Close();
    // Input files should be UTF-8. PIN characters themselves are ASCII digits.
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF)
        bytes.erase(0, 3);
    int chars = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (chars <= 0) { AfxMessageBox(L"Не удалось прочитать файл как UTF-8.", MB_OK | MB_ICONERROR); return; }
    CString content;
    wchar_t* buffer = content.GetBuffer(chars);
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), buffer, chars);
    content.ReleaseBuffer(chars);
    m_editPin.SetWindowText(content);
}

void CPinAnalyzerDlg::OnBnClickedBtnAnalyze()
{
    m_listGood.ResetContent();
    m_listMedium.ResetContent();
    m_listBad.ResetContent();
    const int mode = IsDlgButtonChecked(IDC_RADIO_4) ? 4 : 6;
    CString input;
    m_editPin.GetWindowText(input);
    if (input.IsEmpty()) { AfxMessageBox(L"Введите хотя бы один PIN-код.", MB_OK | MB_ICONINFORMATION); return; }
    ParseAndAnalyze(input, mode);
}

void CPinAnalyzerDlg::ParseAndAnalyze(const CString& text, int mode)
{
    std::vector<CString> pins;
    CString error;
    if (!PinAnalyzerCore::ParsePins(text, mode, pins, error)) {
        AfxMessageBox(error, MB_OK | MB_ICONWARNING); return;
    }
    const std::vector<AnalysisResult> results = PinAnalyzerCore::Analyze(pins, mode);
    for (const auto& result : results) {
        CString line = result.pin + L" — " + result.verdict;
        if (result.category == L"GOOD") m_listGood.AddString(line);
        else if (result.category == L"MEDIUM") m_listMedium.AddString(line);
        else m_listBad.AddString(line);
    }
    if (m_listGood.GetCount() == 0) m_listGood.AddString(L"Нет");
    if (m_listMedium.GetCount() == 0) m_listMedium.AddString(L"Нет");
    if (m_listBad.GetCount() == 0) m_listBad.AddString(L"Нет");

    CString comment;
    m_editComment.GetWindowText(comment);
    comment.Trim();
    if (comment.GetLength() > 1000) comment = comment.Left(1000);
    if (!m_database.SaveAnalysisBatch(m_user, comment, results, error)) {
        AfxMessageBox(L"Анализ выполнен и показан на экране, но не сохранён в БД:\r\n" + error,
                      MB_OK | MB_ICONWARNING);
    } else {
        CString message;
        message.Format(L"Проанализировано и сохранено PIN-кодов: %d.", static_cast<int>(results.size()));
        AfxMessageBox(message, MB_OK | MB_ICONINFORMATION);
    }
}

void CPinAnalyzerDlg::OnBnClickedBtnSave()
{
    auto countReal = [](CListBox& box) {
        int count = 0;
        for (int i = 0; i < box.GetCount(); ++i) {
            CString value; box.GetText(i, value);
            if (value != L"Нет") ++count;
        }
        return count;
    };
    const int total = countReal(m_listGood) + countReal(m_listMedium) + countReal(m_listBad);
    if (total == 0) { AfxMessageBox(L"Нет данных для сохранения.", MB_OK | MB_ICONQUESTION); return; }
    CFileDialog dlg(FALSE, L"txt", L"PinAnalyser_results.txt", OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY,
        L"Текстовые файлы (*.txt)|*.txt|Все файлы (*.*)|*.*||", this);
    if (dlg.DoModal() != IDOK) return;
    CFile file;
    if (!file.Open(dlg.GetPathName(), CFile::modeCreate | CFile::modeWrite | CFile::typeBinary)) {
        AfxMessageBox(L"Не удалось создать файл.", MB_OK | MB_ICONERROR); return;
    }
    const CString report = L"РЕЗУЛЬТАТЫ АНАЛИЗА PIN-КОДОВ\r\n\r\n";
    auto writeUnicode = [&](const CString& value) {
        int bytes = WideCharToMultiByte(CP_UTF8, 0, value.GetString(), value.GetLength(), nullptr, 0, nullptr, nullptr);
        std::string utf8(static_cast<size_t>(bytes), '\0');
        WideCharToMultiByte(CP_UTF8, 0, value.GetString(), value.GetLength(), utf8.data(), bytes, nullptr, nullptr);
        if (!utf8.empty()) file.Write(utf8.data(), static_cast<UINT>(utf8.size()));
    };
    const BYTE bom[] = { 0xEF, 0xBB, 0xBF };
    file.Write(bom, sizeof(bom));
    writeUnicode(report);
    auto writeList = [&](const CString& title, CListBox& box) {
        writeUnicode(title + L"\r\n");
        for (int i = 0; i < box.GetCount(); ++i) {
            CString value; box.GetText(i, value);
            if (value != L"Нет") writeUnicode(value + L"\r\n");
        }
        writeUnicode(L"\r\n");
    };
    writeList(L"ХОРОШИЕ (9-10/10):", m_listGood);
    writeList(L"СРЕДНИЕ (6-8/10):", m_listMedium);
    writeList(L"ПЛОХИЕ (1-5/10):", m_listBad);
    file.Close();
    AfxMessageBox(L"Результаты сохранены в UTF-8.", MB_OK | MB_ICONINFORMATION);
}

void CPinAnalyzerDlg::OnBnClickedHistory()
{
    CHistoryDlg dlg(m_database, m_user, this);
    dlg.DoModal();
}

void CPinAnalyzerDlg::OnBnClickedManageUsers()
{
    if (m_user.role.CompareNoCase(L"ADMIN") != 0) {
        AfxMessageBox(L"Управление пользователями доступно только администратору.",
            MB_OK | MB_ICONWARNING);
        return;
    }

    CManageUsersDlg dlg(m_database, m_user, this);
    dlg.DoModal();
}

void CPinAnalyzerDlg::OnBnClickedSqlConsole()
{
    if (m_user.role.CompareNoCase(L"ADMIN") != 0) {
        AfxMessageBox(L"SQL-консоль доступна только администратору.",
            MB_OK | MB_ICONWARNING);
        return;
    }

    CSqlConsoleDlg dlg(m_database, m_user, this);
    dlg.DoModal();
}
