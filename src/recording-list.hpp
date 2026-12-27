// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QDir>
#include <QDrag>
#include <QFileInfo>
#include <QHeaderView>
#include <QMimeData>
#include <QResizeEvent>
#include <QStyle>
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

protected:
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
