// SPDX-License-Identifier: GPL-2.0-or-later
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/config-file.h>
#include "recording-list.hpp"

#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QTemporaryFile>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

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

QString takeObsPath(char *value)
{
    const auto path = QString::fromUtf8(value);
    bfree(value);
    return path;
}

class PathPanel final : public QWidget {
    QLineEdit *display = new QLineEdit(this);
    QPushButton *open = new QPushButton("打开目录", this);
    QPushButton *choose = new QPushButton("更改目录…", this);
    QToolButton *toggle = new QToolButton(this);
    QLabel *hint = new QLabel(this);
    RecordingList *files = new RecordingList;
    QTimer refreshTimer{this};
    obs_output_t *splitOutput = nullptr;
    bool localRecording = false;

    void updateList()
    {
        const auto count = files->topLevelItemCount();
        toggle->setText(QString("本次录像 (%1)").arg(count));
        toggle->setArrowType(toggle->isChecked() ? Qt::DownArrow : Qt::RightArrow);
        files->setVisible(toggle->isChecked() && count > 0);
        const auto active = files->activeFile();
        hint->setToolTip(QDir::toNativeSeparators(active));
        if (!active.isEmpty())
            hint->setText("录制中  ·  " + QFileInfo(active).fileName());
        else if (!count)
            hint->setText("录制完成后，可从这里拖出文件");
        else
            hint->setText(toggle->isChecked() ? "右键打开文件菜单，拖动可导出，按 Ctrl 或 Shift 多选" : "点击展开文件列表");
    }

    static void fileChanged(void *data, calldata_t *params)
    {
        // OBS emits this on the encoder thread. Copy the name before returning.
        auto *panel = static_cast<PathPanel *>(data);
        const QString next = QString::fromUtf8(calldata_string(params, "next_file"));
        QMetaObject::invokeMethod(panel, [panel, next] {
            if (panel->localRecording && !next.isEmpty()) {
                panel->files->finishFile(next);
                panel->updateList();
            }
        }, Qt::QueuedConnection);
    }

    void detachOutput()
    {
        if (splitOutput) {
            signal_handler_disconnect(obs_output_get_signal_handler(splitOutput), "file_changed", fileChanged, this);
            obs_output_release(splitOutput);
            splitOutput = nullptr;
        }
    }

    void openDirectory()
    {
        const auto path = currentDestination().path;
        if (path.isEmpty() || !QFileInfo(path).isDir() ||
            !QDesktopServices::openUrl(QUrl::fromLocalFile(QDir::fromNativeSeparators(path))))
            QMessageBox::warning(this, title, "无法打开录制目录，请检查文件夹是否存在或驱动器是否已连接。");
    }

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
        open->setEnabled(!path.isEmpty());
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
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(6, 4, 6, 4);
        layout->setSpacing(4);
        auto *bar = new QHBoxLayout;
        bar->setSpacing(6);
        display->setReadOnly(true);
        display->setAccessibleName("当前录制目录");
        display->setMinimumWidth(88);
        display->setMaxLength(32767);
        open->setIcon(style()->standardIcon(QStyle::SP_DirOpenIcon));
        open->setToolTip("在文件资源管理器中打开当前录制目录");
        bar->addWidget(display, 1);
        bar->addWidget(open);
        bar->addWidget(choose);
        layout->addLayout(bar);
        auto *session = new QHBoxLayout;
        toggle->setCheckable(true);
        toggle->setChecked(true);
        toggle->setIconSize({12, 12});
        toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        toggle->setAutoRaise(true);
        toggle->setToolTip("展开或收起本次启动以来保存的录像");
        hint->setTextFormat(Qt::PlainText);
        hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        session->addWidget(toggle);
        session->addWidget(hint, 1);
        layout->addLayout(session);
        layout->addWidget(files, 1);
        updateList();
        connect(toggle, &QToolButton::toggled, this, [this] {
            updateList();
            auto *dock = qobject_cast<QDockWidget *>(parentWidget());
            auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
            if (!dock || !main)
                return;
            if (dock->isFloating())
                dock->resize(dock->width(), dock->sizeHint().height());
            else if (main->dockWidgetArea(dock) == Qt::BottomDockWidgetArea ||
                     main->dockWidgetArea(dock) == Qt::TopDockWidgetArea)
                main->resizeDocks({dock}, {dock->sizeHint().height()}, Qt::Vertical);
        });
        connect(open, &QPushButton::clicked, this, &PathPanel::openDirectory);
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

    void recordingStarted()
    {
        const auto dest = currentDestination();
        localRecording = dest.key != nullptr;
        if (!localRecording)
            return;
        files->beginFile(takeObsPath(obs_frontend_get_last_recording()));
        if (qstrcmp(dest.key, "RecFilePath") == 0) {
            splitOutput = obs_frontend_get_recording_output();
            if (splitOutput)
                signal_handler_connect(obs_output_get_signal_handler(splitOutput), "file_changed", fileChanged, this);
        }
        updateList();
        refresh();
    }

    void recordingStopped()
    {
        detachOutput();
        if (!localRecording)
            return;
        localRecording = false;
        const auto last = takeObsPath(obs_frontend_get_last_recording());
        const auto active = files->activeFile();
        files->finishFile();
        if (!last.isEmpty() && QDir::fromNativeSeparators(last) != active)
            files->addSavedFile(last);
        updateList();
        refresh();
    }

    void replaySaved()
    {
        files->addSavedFile(takeObsPath(obs_frontend_get_last_replay()));
        updateList();
    }

    void stop()
    {
        refreshTimer.stop();
        localRecording = false;
        detachOutput();
    }
};

void frontendEvent(obs_frontend_event event, void *data)
{
    auto *panel = static_cast<PathPanel *>(data);
    if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING)
        panel->start();
    else if (event == OBS_FRONTEND_EVENT_RECORDING_STARTED)
        panel->recordingStarted();
    else if (event == OBS_FRONTEND_EVENT_RECORDING_STOPPED)
        panel->recordingStopped();
    else if (event == OBS_FRONTEND_EVENT_REPLAY_BUFFER_SAVED)
        panel->replaySaved();
    else if (event == OBS_FRONTEND_EVENT_EXIT)
        panel->stop();
}
} // namespace

const char *obs_module_name() { return title; }
const char *obs_module_description() { return "打开或更改录制目录，拖出本次启动后保存的录像。"; }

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
