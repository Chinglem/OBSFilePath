// SPDX-License-Identifier: GPL-2.0-or-later
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/config-file.h>

#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMainWindow>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QTemporaryFile>
#include <QTimer>

OBS_DECLARE_MODULE()

namespace {
constexpr char dockId[] = "recordingPathDock";
constexpr char title[] = "录制位置";

struct Destination {
    config_t *profile = nullptr;
    const char *section = nullptr;
    const char *key = nullptr;
    QString path;
};

Destination currentDestination()
{
    auto *profile = obs_frontend_get_profile_config();
    if (!profile)
        return {};

    auto read = [profile](const char *section, const char *key) {
        return QString::fromUtf8(config_get_string(profile, section, key));
    };
    const char *section = "SimpleOutput";
    const char *key = "FilePath";
    if (read("Output", "Mode").compare("Advanced", Qt::CaseInsensitive) == 0) {
        section = "AdvOut";
        key = "RecFilePath";
        if (read(section, "RecType").compare("FFmpeg", Qt::CaseInsensitive) == 0) {
            if (!config_get_bool(profile, section, "FFOutputToFile"))
                return {profile, section, nullptr, {}};
            key = "FFFilePath";
        }
    }
    return {profile, section, key, read(section, key)};
}

QString disabledReason(const Destination &dest)
{
    if (!dest.profile)
        return "正在读取 OBS 配置…";
    if (!dest.key)
        return "FFmpeg 正在输出到网址，没有本地录制目录";
    if (obs_frontend_recording_active())
        return "停止录制后即可更改目录";
    if (obs_frontend_replay_buffer_active())
        return "停止回放缓存后即可更改目录";
    return {};
}

QString saveDirectory(const Destination &before, const QString &selected)
{
    const auto dest = currentDestination();
    const auto reason = disabledReason(dest);
    if (!reason.isEmpty())
        return reason;
    // The native folder dialog can process profile and output changes.
    if (dest.profile != before.profile || qstrcmp(dest.key, before.key) != 0 || dest.path != before.path)
        return "OBS 配置或录制位置已更改，请重新选择目录。";

    const auto path = QDir::toNativeSeparators(selected);
    if (path == QDir::toNativeSeparators(dest.path))
        return {};
    {
        QTemporaryFile probe(QDir(selected).filePath(".obs-write-test-XXXXXX"));
        if (!probe.open())
            return "无法在所选目录中创建文件，请检查目录和写入权限。";
    }

    const bool hadValue = config_has_user_value(dest.profile, dest.section, dest.key);
    config_set_string(dest.profile, dest.section, dest.key, path.toUtf8().constData());
    if (config_save_safe(dest.profile, "tmp", "bak") == CONFIG_SUCCESS)
        return {};

    if (hadValue)
        config_set_string(dest.profile, dest.section, dest.key, dest.path.toUtf8().constData());
    else
        config_remove_value(dest.profile, dest.section, dest.key);
    return "无法保存 OBS 配置，已保留原录制位置。请检查配置目录的写入权限。";
}

class PathPanel final : public QWidget {
    QLineEdit *display = new QLineEdit(this);
    QPushButton *choose = new QPushButton("更改目录…", this);
    QTimer refreshTimer{this};

    void refresh()
    {
        const auto dest = currentDestination();
        const auto reason = disabledReason(dest);
        const auto path = QDir::toNativeSeparators(dest.path);
        if (display->text() != path) {
            display->setText(path);
            display->setToolTip(path);
        }
        display->setPlaceholderText(dest.key ? "尚未设置录制目录" : reason);
        choose->setEnabled(reason.isEmpty());
        choose->setToolTip(reason.isEmpty() ? "选择 OBS 保存新录像的文件夹" : reason);
    }

    void chooseDirectory()
    {
        const auto before = currentDestination();
        if (!disabledReason(before).isEmpty()) {
            refresh();
            return;
        }
        QPointer<PathPanel> guard(this);
        const auto selected = QFileDialog::getExistingDirectory(
            this, "选择录制目录", before.path, QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        if (!guard || selected.isEmpty())
            return;
        const auto error = saveDirectory(before, selected);
        refresh();
        if (!error.isEmpty())
            QMessageBox::warning(this, title, error);
    }

public:
    PathPanel()
    {
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(6, 4, 6, 4);
        layout->setSpacing(6);
        display->setReadOnly(true);
        display->setAccessibleName("当前录制目录");
        display->setMinimumWidth(88);
        display->setMaxLength(32767);
        choose->setIcon(style()->standardIcon(QStyle::SP_DirOpenIcon));
        layout->addWidget(display, 1);
        layout->addWidget(choose);
        connect(choose, &QPushButton::clicked, this, &PathPanel::chooseDirectory);
        // OBS has no dedicated event for a path edited in Settings.
        refreshTimer.setInterval(500);
        connect(&refreshTimer, &QTimer::timeout, this, &PathPanel::refresh);
    }

    void start()
    {
        refresh();
        refreshTimer.start();
        auto *user = obs_frontend_get_user_config();
        auto *dock = qobject_cast<QDockWidget *>(parentWidget());
        auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
        if (user && dock && main && !config_get_bool(user, dockId, "Initialized")) {
            // OBS registers new docks hidden. Only choose a layout on first use.
            main->addDockWidget(Qt::BottomDockWidgetArea, dock, Qt::Vertical);
            dock->setFloating(false);
            dock->show();
            main->resizeDocks({dock}, {dock->sizeHint().height()}, Qt::Vertical);
            config_set_bool(user, dockId, "Initialized", true);
        }
    }

    void stop() { refreshTimer.stop(); }
};

void frontendEvent(obs_frontend_event event, void *data)
{
    auto *panel = static_cast<PathPanel *>(data);
    if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING)
        panel->start();
    else if (event == OBS_FRONTEND_EVENT_EXIT)
        panel->stop();
}
} // namespace

const char *obs_module_name() { return title; }
const char *obs_module_description() { return "在停靠窗口中查看和更改 OBS 的录制目录。"; }

bool obs_module_load()
{
    auto *panel = new PathPanel;
    if (!obs_frontend_add_dock_by_id(dockId, title, panel)) {
        delete panel;
        return false;
    }
    // OBS owns the dock and its content until frontend shutdown.
    obs_frontend_add_event_callback(frontendEvent, panel);
    return true;
}
