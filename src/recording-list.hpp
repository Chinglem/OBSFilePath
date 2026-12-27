// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "shell-menu.hpp"
#include <QContextMenuEvent>
#include <QDir>
#include <QDrag>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QMimeData>
#include <QPointer>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QStyle>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>

// Rows are scoped to this widget's lifetime. Never enumerate a recording
// directory: it may contain older videos or files created by another program.
class RecordingList final : public QTreeWidget {
    QString activePath;

    static QString localPath(const QString &path)
    {
        const auto clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
        return QDir::isAbsolutePath(clean) && !clean.startsWith(':') ? clean : QString();
    }

    void forgetPath(const QString &path)
    {
        for (int i = 0; i < topLevelItemCount(); ++i) {
            const auto saved = topLevelItem(i)->data(0, Qt::UserRole).toString();
            if (saved.compare(path, Qt::CaseInsensitive) == 0) {
                delete takeTopLevelItem(i);
                return;
            }
        }
    }

    void renameFile(const QPersistentModelIndex &index)
    {
        const QString oldPath = index.data(Qt::UserRole).toString();
        const QFileInfo info(oldPath);
        bool ok = false;
        QPointer<RecordingList> guard(this);
        const auto name = QInputDialog::getText(this, "重命名录像", "文件名（含扩展名）",
                                                QLineEdit::Normal, info.fileName(), &ok);
        if (!guard || !ok || !index.isValid() || name == info.fileName())
            return;
        static const QRegularExpression invalid(R"([<>:"/\\|?*\x00-\x1f])");
        if (name.isEmpty() || name.endsWith('.') || name.endsWith(' ') || name.contains(invalid)) {
            QMessageBox::warning(this, "重命名录像", "请输入有效的 Windows 文件名。");
            return;
        }
        const auto path = info.dir().filePath(name);
        if (QFileInfo::exists(path) || !QFile::rename(oldPath, path)) {
            QMessageBox::warning(this, "重命名录像", "无法重命名，请检查文件是否被占用或已有同名文件。");
            return;
        }
        auto *row = itemFromIndex(index);
        row->setText(0, name);
        row->setData(0, Qt::UserRole, path);
        for (int column = 0; column < 2; ++column)
            row->setToolTip(column, QDir::toNativeSeparators(path));
    }

protected:
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        const bool keyboard = event->reason() == QContextMenuEvent::Keyboard;
        auto *row = keyboard ? currentItem() : itemAt(event->pos());
        if (!row)
            return;
        if (!row->isSelected())
            setCurrentItem(row, 0, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);

        const auto urls = selectedFiles();
        // Never run a multi-file command on a silently reduced selection.
        if (urls.isEmpty() || urls.size() != selectedItems().size())
            return;
        const auto pos = keyboard ? visualItemRect(row).center() : event->pos();
        const QPersistentModelIndex index(indexFromItem(row, 0));
        QList<QPersistentModelIndex> indices;
        for (auto *item : selectedItems())
            indices.append(indexFromItem(item, 0));
        QPointer<RecordingList> guard(this);
        const auto result = ShellMenu::show(window(), viewport()->mapTo(window(), pos), urls,
                                            !keyboard && event->modifiers().testFlag(Qt::ShiftModifier));
        if (!guard)
            return;
        if (result == ShellMenu::Result::Rename && index.isValid())
            renameFile(index);
        else if (result == ShellMenu::Result::Failed)
            QMessageBox::warning(this, "本次录像", "Windows 无法处理此操作，请检查文件是否可用。");
        else if (result == ShellMenu::Result::Invoked) {
            for (const auto &selected : indices) {
                if (selected.isValid() && !QFileInfo(selected.data(Qt::UserRole).toString()).isFile()) {
                    auto *item = itemFromIndex(selected);
                    item->setText(1, "文件已移走或不可用");
                    item->setIcon(0, style()->standardIcon(QStyle::SP_MessageBoxWarning));
                }
            }
            QTimer::singleShot(500, this, [guard, indices] {
                if (!guard) return;
                for (const auto &selected : indices) {
                    if (!selected.isValid()) continue;
                    const auto path = selected.data(Qt::UserRole).toString();
                    const QFileInfo info(path);
                    if (!info.isFile()) continue;
                    auto *item = guard->itemFromIndex(selected);
                    item->setText(0, info.fileName());
                    item->setText(1, QDir::toNativeSeparators(info.absolutePath()));
                    item->setIcon(0, guard->style()->standardIcon(QStyle::SP_FileIcon));
                    for (int column = 0; column < 2; ++column)
                        item->setToolTip(column, QDir::toNativeSeparators(path));
                }
            });
        }
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QTreeWidget::resizeEvent(event);
        setColumnWidth(0, qBound(130, viewport()->width() * 45 / 100, 360));
    }

    void startDrag(Qt::DropActions) override
    {
        const auto urls = selectedFiles();
        if (urls.isEmpty())
            return;
        // Qt exposes local file URLs as CF_HDROP to native Windows targets.
        auto *mime = new QMimeData;
        mime->setUrls(urls);
        auto *drag = new QDrag(this);
        drag->setMimeData(mime);
        drag->exec(Qt::CopyAction | Qt::LinkAction, Qt::CopyAction);
    }

public:
    RecordingList()
    {
        setAccessibleName("本次启动后保存的录像");
        setColumnCount(2);
        setHeaderLabels({"文件名", "所在目录"});
        setHeaderHidden(true);
        header()->setStretchLastSection(true);
        setRootIsDecorated(false);
        setUniformRowHeights(true);
        setTextElideMode(Qt::ElideMiddle);
        setSelectionMode(ExtendedSelection);
        setSelectionBehavior(SelectRows);
        setDragDropMode(DragOnly);
        setDragEnabled(true);
        setEditTriggers(NoEditTriggers);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollMode(ScrollPerPixel);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setMinimumHeight(fontMetrics().height() * 2 + 24);
    }

    QSize sizeHint() const override { return {420, fontMetrics().height() * 3 + 24}; }
    const QString &activeFile() const { return activePath; }

    void beginFile(const QString &path)
    {
        activePath = localPath(path);
        // "Overwrite if file exists" can reuse a previous row's path.
        if (!activePath.isEmpty())
            forgetPath(activePath);
    }

    void addSavedFile(const QString &path)
    {
        const QString file = localPath(path);
        if (file.isEmpty() || file.compare(activePath, Qt::CaseInsensitive) == 0)
            return;
        const QFileInfo info(file);
        if (!info.isFile())
            return;
        forgetPath(file);
        auto *row = new QTreeWidgetItem({info.fileName(), QDir::toNativeSeparators(info.absolutePath())});
        row->setData(0, Qt::UserRole, file);
        row->setIcon(0, style()->standardIcon(QStyle::SP_FileIcon));
        for (int column = 0; column < 2; ++column)
            row->setToolTip(column, QDir::toNativeSeparators(file));
        insertTopLevelItem(0, row);
    }

    void finishFile(const QString &next = {})
    {
        const auto finished = activePath;
        beginFile(next);
        addSavedFile(finished);
    }

    QList<QUrl> selectedFiles()
    {
        QList<QUrl> urls;
        for (auto *row : selectedItems()) {
            const QString path = row->data(0, Qt::UserRole).toString();
            const QFileInfo info(path);
            if (!info.isFile()) {
                row->setText(1, "文件已移走或不可用");
                row->setIcon(0, style()->standardIcon(QStyle::SP_MessageBoxWarning));
                continue;
            }
            row->setText(1, QDir::toNativeSeparators(info.absolutePath()));
            row->setIcon(0, style()->standardIcon(QStyle::SP_FileIcon));
            urls.append(QUrl::fromLocalFile(path));
        }
        return urls;
    }
};
