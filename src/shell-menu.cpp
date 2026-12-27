// SPDX-License-Identifier: GPL-2.0-or-later
#include "shell-menu.hpp"

#include <QDir>
#include <QFileInfo>
#include <QScopeGuard>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <vector>

namespace ShellMenu {
using Microsoft::WRL::ComPtr;
constexpr UINT firstCommand = 1;
constexpr UINT lastCommand = 0x7fff;

// Windows supplies the menu, including the handlers registered for each
// file type. Absolute PIDLs allow selections from different recording folders.
static HRESULT bindSelection(const QList<QUrl> &files, IContextMenu **result)
{
    if (files.isEmpty())
        return E_INVALIDARG;
    std::vector<PCIDLIST_ABSOLUTE> ids;
    ids.reserve(files.size());
    const auto freeIds = qScopeGuard([&] {
        for (auto id : ids)
            CoTaskMemFree(const_cast<PIDLIST_ABSOLUTE>(id));
    });
    for (const auto &url : files) {
        if (!url.isLocalFile())
            return E_INVALIDARG;
        const auto path = QDir::toNativeSeparators(url.toLocalFile()).toStdWString();
        PIDLIST_ABSOLUTE id = nullptr;
        HRESULT hr = SHParseDisplayName(path.c_str(), nullptr, &id, 0, nullptr);
        if (FAILED(hr))
            return hr;
        ids.push_back(id);
    }
    // Explorer obtains a file menu from the files' common parent folder.
    // BindToHandler(BHID_SFUIObject) on an item array is not implemented by
    // every Windows shell provider, even when the ordinary files are valid.
    QString commonPath = QFileInfo(files.first().toLocalFile()).absolutePath();
    for (const auto &url : files) {
        const auto fullPath = QFileInfo(url.toLocalFile()).absoluteFilePath();
        while (!commonPath.isEmpty()) {
            const auto relative = QDir::fromNativeSeparators(QDir(commonPath).relativeFilePath(fullPath));
            if (!QDir::isAbsolutePath(relative) && relative != ".." && !relative.startsWith("../"))
                break;
            const auto parent = QFileInfo(commonPath).absolutePath();
            if (parent.compare(commonPath, Qt::CaseInsensitive) == 0)
                return E_INVALIDARG;
            commonPath = parent;
        }
        if (commonPath.isEmpty())
            return E_INVALIDARG;
    }
    PIDLIST_ABSOLUTE folderId = nullptr;
    const auto nativeFolder = QDir::toNativeSeparators(commonPath).toStdWString();
    HRESULT hr = SHParseDisplayName(nativeFolder.c_str(), nullptr, &folderId, 0, nullptr);
    if (FAILED(hr))
        return hr;
    const auto freeFolder = qScopeGuard([&] { CoTaskMemFree(folderId); });
    ComPtr<IShellFolder> folder;
    hr = SHBindToObject(nullptr, folderId, nullptr, IID_PPV_ARGS(&folder));
    if (FAILED(hr))
        return hr;
    std::vector<PCUITEMID_CHILD> children;
    children.reserve(ids.size());
    for (const auto &id : ids) {
        const auto child = ILFindChild(folderId, id);
        if (!child)
            return E_INVALIDARG;
        children.push_back(child);
    }
    return folder->GetUIObjectOf(nullptr, static_cast<UINT>(children.size()),
                                 reinterpret_cast<PCUITEMID_CHILD_ARRAY>(children.data()),
                                 IID_IContextMenu, nullptr, reinterpret_cast<void **>(result));
}

struct MenuMessages {
    ComPtr<IContextMenu2> menu2;
    ComPtr<IContextMenu3> menu3;

    // Submenus such as Open With are populated lazily by Explorer extensions.
    static LRESULT CALLBACK forward(HWND owner, UINT msg, WPARAM wp, LPARAM lp,
                                    UINT_PTR, DWORD_PTR data)
    {
        auto *self = reinterpret_cast<MenuMessages *>(data);
        if (msg == WM_INITMENUPOPUP || msg == WM_MENUCHAR ||
            ((msg == WM_DRAWITEM || msg == WM_MEASUREITEM) && wp == 0)) {
            LRESULT result = 0;
            if (self->menu3 && self->menu3->HandleMenuMsg2(msg, wp, lp, &result) == S_OK)
                return result;
            if (!self->menu3 && self->menu2 && msg != WM_MENUCHAR &&
                self->menu2->HandleMenuMsg(msg, wp, lp) == S_OK)
                return msg == WM_INITMENUPOPUP ? 0 : TRUE;
        }
        return DefSubclassProc(owner, msg, wp, lp);
    }
};

static UINT track(HWND owner, POINT point, HMENU menu, IContextMenu *context)
{
    MenuMessages messages;
    if (FAILED(context->QueryInterface(IID_PPV_ARGS(&messages.menu3))))
        context->QueryInterface(IID_PPV_ARGS(&messages.menu2));
    const auto id = reinterpret_cast<UINT_PTR>(&messages);
    if (!SetWindowSubclass(owner, MenuMessages::forward, id, id))
        return 0;
    const auto detach = qScopeGuard([&] { RemoveWindowSubclass(owner, MenuMessages::forward, id); });
    return TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                            point.x, point.y, owner, nullptr);
}

Result show(QWidget *window, QPoint position, const QList<QUrl> &files, bool extended)
{
    const HWND owner = reinterpret_cast<HWND>(window->winId());
    const auto pixel = position * window->devicePixelRatioF();
    POINT point{pixel.x(), pixel.y()};
    if (!ClientToScreen(owner, &point) || FAILED(OleInitialize(nullptr)))
        return Result::Failed;
    const auto uninitialize = qScopeGuard([] { OleUninitialize(); });
    ComPtr<IContextMenu> context;
    if (FAILED(bindSelection(files, &context)))
        return Result::Failed;
    const auto menu = CreatePopupMenu();
    if (!menu)
        return Result::Failed;
    const auto destroy = qScopeGuard([&] { DestroyMenu(menu); });
    UINT flags = CMF_NORMAL | CMF_ITEMMENU;
    if (extended)
        flags |= CMF_EXTENDEDVERBS;
    if (files.size() == 1)
        flags |= CMF_CANRENAME;
    if (FAILED(context->QueryContextMenu(menu, 0, firstCommand, lastCommand, flags)) ||
        GetMenuItemCount(menu) <= 0)
        return Result::Failed;

    const auto command = track(owner, point, menu, context.Get());
    if (!command || !IsWindow(owner))
        return Result::Cancelled;
    const UINT offset = command - firstCommand;
    // Explorer delegates inline rename to the view that owns the menu.
    wchar_t verb[64]{};
    if (files.size() == 1 &&
        SUCCEEDED(context->GetCommandString(offset, GCS_VERBW, nullptr, reinterpret_cast<char *>(verb), 64)) &&
        _wcsicmp(verb, L"rename") == 0)
        return Result::Rename;

    CMINVOKECOMMANDINFOEX info{};
    info.cbSize = sizeof(info);
    info.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
    if (GetKeyState(VK_SHIFT) < 0)
        info.fMask |= CMIC_MASK_SHIFT_DOWN;
    if (GetKeyState(VK_CONTROL) < 0)
        info.fMask |= CMIC_MASK_CONTROL_DOWN;
    info.hwnd = owner;
    info.lpVerb = MAKEINTRESOURCEA(offset);
    info.lpVerbW = MAKEINTRESOURCEW(offset);
    info.nShow = SW_SHOWNORMAL;
    info.ptInvoke = point;
    const HRESULT hr = context->InvokeCommand(reinterpret_cast<CMINVOKECOMMANDINFO *>(&info));
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED) || hr == E_ABORT)
        return Result::Cancelled;
    return SUCCEEDED(hr) ? Result::Invoked : Result::Failed;
}
} // namespace ShellMenu
