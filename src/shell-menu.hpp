// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QPoint>
#include <QUrl>
#include <QWidget>

namespace ShellMenu {
enum class Result { Cancelled, Invoked, Rename, Failed };

// position is relative to the top-level window in Qt logical pixels.
Result show(QWidget *window, QPoint position, const QList<QUrl> &files, bool extended);
} // namespace ShellMenu
