// SPDX-License-Identifier: GPL-2.0-or-later
// Real libobs configuration files, with a stand-in for the OBS main window.
#include "../src/recording-path-dock.cpp"
#include <QApplication>
#include <QTemporaryDir>
#include <cstdio>

static config_t *profile;
static bool recording, replay;
static QMainWindow *window;
static obs_frontend_event_cb onEvent;
static void *eventData;

config_t *obs_frontend_get_profile_config() { return profile; }
config_t *obs_frontend_get_user_config() { return profile; }
bool obs_frontend_recording_active() { return recording; }
bool obs_frontend_replay_buffer_active() { return replay; }
void *obs_frontend_get_main_window() { return window; }
void obs_frontend_add_event_callback(obs_frontend_event_cb callback, void *data)
{
    onEvent = callback;
    eventData = data;
}
bool obs_frontend_add_dock_by_id(const char *id, const char *name, void *widget)
{
    auto *dock = new QDockWidget(name, window);
    dock->setObjectName(id);
    dock->setWidget(static_cast<QWidget *>(widget));
    window->addDockWidget(Qt::RightDockWidgetArea, dock);
    dock->hide();
    dock->setFloating(true);
    return true;
}

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "Failed line %d: %s\n", __LINE__, #expr); return 1; } } while (false)

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QMainWindow main;
    window = &main;
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    QDir dir(tmp.path());
    CHECK(dir.mkdir("中文 录像"));
    const QString folder = dir.filePath("中文 录像");
    const QString native = QDir::toNativeSeparators(folder);
    const QByteArray ini = dir.filePath("basic.ini").toUtf8();
    CHECK(config_open(&profile, ini.constData(), CONFIG_OPEN_ALWAYS) == CONFIG_SUCCESS);
    config_set_default_string(profile, "SimpleOutput", "FilePath", "C:/default");
    config_remove_value(profile, "SimpleOutput", "FilePath"); // Exercise a default with no override.
    CHECK(obs_module_load());
    onEvent(OBS_FRONTEND_EVENT_FINISHED_LOADING, eventData);
    auto *dock = main.findChild<QDockWidget *>(dockId);
    CHECK(dock && !dock->isHidden() && !dock->isFloating());
    auto *display = dock->findChild<QLineEdit *>();
    CHECK(display && display->isReadOnly() && display->text() == QDir::toNativeSeparators("C:/default"));

    const auto simple = currentDestination();
    CHECK(!saveDirectory(simple, dir.filePath("missing")).isEmpty());
    CHECK(!config_has_user_value(profile, simple.section, simple.key));
    CHECK(dir.mkdir("basic.ini.tmp")); // Block the safe-save temporary file.
    CHECK(!saveDirectory(simple, folder).isEmpty());
    CHECK(!config_has_user_value(profile, simple.section, simple.key));
    CHECK(dir.rmdir("basic.ini.tmp"));
    CHECK(saveDirectory(simple, folder).isEmpty());
    CHECK(currentDestination().path == native);
    CHECK(!saveDirectory(simple, tmp.path()).isEmpty());
    CHECK(dir.mkdir("basic.ini.tmp"));
    CHECK(!saveDirectory(currentDestination(), tmp.path()).isEmpty());
    CHECK(currentDestination().path == native);
    CHECK(dir.rmdir("basic.ini.tmp"));
    config_close(profile);
    CHECK(config_open(&profile, ini.constData(), CONFIG_OPEN_EXISTING) == CONFIG_SUCCESS);
    CHECK(currentDestination().path == native);

    auto original = currentDestination();
    recording = true;
    CHECK(!saveDirectory(original, tmp.path()).isEmpty());
    recording = false;
    replay = true;
    CHECK(!saveDirectory(original, tmp.path()).isEmpty());
    replay = false;
    config_set_string(profile, "Output", "Mode", "Advanced");
    CHECK(!saveDirectory(original, tmp.path()).isEmpty());
    CHECK(saveDirectory(currentDestination(), tmp.path()).isEmpty());
    CHECK(QString::fromUtf8(config_get_string(profile, "AdvOut", "RecFilePath")) == QDir::toNativeSeparators(tmp.path()));
    config_set_string(profile, "AdvOut", "RecType", "FFmpeg");
    config_set_bool(profile, "AdvOut", "FFOutputToFile", false);
    CHECK(!currentDestination().key);
    CHECK(!saveDirectory(currentDestination(), folder).isEmpty());
    config_set_bool(profile, "AdvOut", "FFOutputToFile", true);
    CHECK(saveDirectory(currentDestination(), folder).isEmpty());
    CHECK(QString::fromUtf8(config_get_string(profile, "AdvOut", "FFFilePath")) == native);
    CHECK(QString::fromUtf8(config_get_string(profile, "SimpleOutput", "FilePath")) == native);
    onEvent(OBS_FRONTEND_EVENT_EXIT, eventData);
    config_close(profile);
    std::puts("PASS: dock, safe save, rollback, Unicode, active outputs, mode changes, FFmpeg");
}
