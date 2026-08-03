#pragma once

#include <windows.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <filesystem>
#include <optional>
#include <string>

namespace chromalite {

inline std::optional<std::filesystem::path> ShowOpenJsonDialog(
    HWND owner,
    const wchar_t* title,
    const wchar_t* filterLabel,
    const wchar_t* allFilesLabel) {
    Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.GetAddressOf())))) {
        return std::nullopt;
    }
    const COMDLG_FILTERSPEC filters[] = {{filterLabel, L"*.json"}, {allFilesLabel, L"*.*"}};
    dialog->SetFileTypes(static_cast<UINT>(std::size(filters)), filters);
    dialog->SetFileTypeIndex(1);
    dialog->SetTitle(title);
    dialog->SetOptions(FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    if (FAILED(dialog->Show(owner))) {
        return std::nullopt;
    }
    Microsoft::WRL::ComPtr<IShellItem> item;
    if (FAILED(dialog->GetResult(item.GetAddressOf()))) {
        return std::nullopt;
    }
    PWSTR rawPath = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath))) {
        return std::nullopt;
    }
    std::filesystem::path path(rawPath);
    CoTaskMemFree(rawPath);
    return path;
}

inline std::optional<std::filesystem::path> ShowSaveJsonDialog(
    HWND owner,
    const wchar_t* title,
    const std::wstring& suggestedName,
    const wchar_t* filterLabel,
    const wchar_t* allFilesLabel) {
    Microsoft::WRL::ComPtr<IFileSaveDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.GetAddressOf())))) {
        return std::nullopt;
    }
    const COMDLG_FILTERSPEC filters[] = {{filterLabel, L"*.json"}, {allFilesLabel, L"*.*"}};
    dialog->SetFileTypes(static_cast<UINT>(std::size(filters)), filters);
    dialog->SetFileTypeIndex(1);
    dialog->SetDefaultExtension(L"json");
    dialog->SetFileName(suggestedName.c_str());
    dialog->SetTitle(title);
    dialog->SetOptions(FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    if (FAILED(dialog->Show(owner))) {
        return std::nullopt;
    }
    Microsoft::WRL::ComPtr<IShellItem> item;
    if (FAILED(dialog->GetResult(item.GetAddressOf()))) {
        return std::nullopt;
    }
    PWSTR rawPath = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath))) {
        return std::nullopt;
    }
    std::filesystem::path path(rawPath);
    CoTaskMemFree(rawPath);
    return path;
}

} // namespace chromalite
