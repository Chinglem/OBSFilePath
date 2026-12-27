param(
    [Parameter(Mandatory)][string]$ObsSource,
    [Parameter(Mandatory)][string]$QtRoot,
    [switch]$Test
)
$ErrorActionPreference = "Stop"
$ObsSource = (Resolve-Path -LiteralPath $ObsSource).Path
$QtRoot = (Resolve-Path -LiteralPath $QtRoot).Path
$build = Join-Path $PSScriptRoot "build"
New-Item -ItemType Directory -Force -Path $build | Out-Null
Push-Location $build
try {
    # Generate x64 import libraries for the small C API surface used here.
    $obs = @("config_get_string","config_get_bool","config_set_string","config_set_bool",
             "config_save_safe","config_remove_value","config_has_user_value","bfree",
             "obs_output_get_signal_handler","obs_output_release","calldata_get_string",
             "signal_handler_connect","signal_handler_disconnect")
    $frontend = @("obs_frontend_get_main_window","obs_frontend_add_dock_by_id",
                  "obs_frontend_add_event_callback","obs_frontend_get_profile_config",
                  "obs_frontend_get_user_config","obs_frontend_recording_active",
                  "obs_frontend_replay_buffer_active","obs_frontend_get_recording_output",
                  "obs_frontend_get_last_recording","obs_frontend_get_last_replay")
    if ($Test) { $obs += @("config_open","config_close","config_set_default_string","bmemdup") }
    foreach ($name in @("obs","obs-frontend-api")) {
        $symbols = if ($name -eq "obs") { $obs } else { $frontend }
        @("LIBRARY $name.dll","EXPORTS") + $symbols | Set-Content "$name.def" -Encoding ascii
        & lib.exe /nologo /machine:x64 "/def:$name.def" "/out:$name.lib"
        if ($LASTEXITCODE) { throw "Could not generate $name.lib" }
    }

    # The module only uses the public API version in obs-config.h.
    @("#pragma once","#define OBS_RELEASE_CANDIDATE 0","#define OBS_BETA 0") |
        Set-Content obsconfig.h -Encoding ascii
    $flags = @("/nologo","/std:c++17","/Zc:__cplusplus","/permissive-","/utf-8","/EHsc","/MD","/O2","/W4",
               "/DWIN32_LEAN_AND_MEAN","/DNOMINMAX","/DQT_NO_DEBUG","/I.",
               "/external:W0","/external:I$ObsSource\libobs","/external:I$ObsSource\frontend\api",
               "/external:I$QtRoot\include","/external:I$QtRoot\include\QtCore",
               "/external:I$QtRoot\include\QtGui","/external:I$QtRoot\include\QtWidgets")
    $libs = @("/link","/LIBPATH:$QtRoot\lib","Qt6Widgets.lib","Qt6Gui.lib","Qt6Core.lib",
              "obs.lib","Shell32.lib","Ole32.lib","User32.lib","Comctl32.lib","Uuid.lib","/OPT:REF","/OPT:ICF")
    & cl.exe @flags /LD ..\src\recording-path-dock.cpp ..\src\shell-menu.cpp @libs obs-frontend-api.lib /OUT:recording-path-dock.dll
    if ($LASTEXITCODE) { throw "Could not build plugin" }
    if ($Test) {
        & cl.exe @flags ..\tests\test.cpp shell-menu.obj @libs /OUT:test.exe
        if ($LASTEXITCODE) { throw "Could not build tests" }
        & .\test.exe
        if ($LASTEXITCODE) { throw "Test failure: $LASTEXITCODE" }
    }
} finally {
    Pop-Location
}
