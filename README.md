# OBS 录制位置

在 OBS 里直接把刚录好的视频拖到文件夹、剪辑软件或聊天窗口。停靠窗口会列出本次启动后保存的录像，也能打开或更改录制目录。已在 Windows x64 的 OBS Studio 32.2.2 上测试，使用 OBS 自带的 Qt 6.11.1。

**[下载 Windows x64 插件](https://github.com/Chinglem/OBSFilePath/releases/latest/download/OBS-Recording-Path-Windows-x64.zip)** · [查看发布记录](https://github.com/Chinglem/OBSFilePath/releases) · [安装说明](#手动安装或卸载)

![在 OBS 中显示的录制位置停靠窗口，路径为示例](preview.png)

## 使用

1. 安装后完整退出并重新打开 OBS。首次启动会在主窗口底部显示「录制位置」。可以拖动标题栏调整停靠位置，或双击标题栏浮动显示。
2. 点击「打开目录」在资源管理器中查看当前录制文件夹。点击「更改目录…」选择新文件夹。已有录像保留原位，取消选择不会修改设置。
3. 录制完成后，从「本次录像」列表拖动一行到支持文件拖放的应用或文件夹。按住 Ctrl 或 Shift 可多选。拖到文件夹默认复制，原文件保留在录制目录。
4. 点击「本次录像」可收起或展开列表。若关闭了窗口，可从「停靠窗口 → 录制位置」找回。若标题栏被锁定，可在「停靠窗口」菜单里解除锁定。

## 本次录像

- 列表按保存时间倒序显示文件名和所在目录，鼠标悬停可查看完整路径。录制过程中显示当前文件名，已经写完的分段可以先拖出。手动保存的回放缓存也会加入列表。
- 更改目录或切换配置不会清空列表。退出 OBS 后清空记录，磁盘上的录像不受影响。插件不扫描目录，也不读取上次启动的历史记录。
- 在录像行上右键可打开 Windows 原生文件菜单，包括「打开方式」「发送到」「复制」「剪切」「删除」「重命名」和已安装软件的扩展操作。按住 Shift 再右键可显示完整菜单。删除或移动的文件会标记为不可用。
- 列表使用 OBS 报告的原始文件路径。开启自动转封装后，额外生成的副本不会单独列出。如果在外部移动或删除文件，拖动时会标明文件不可用，并跳过该项。
- 若 Windows 阻止跨程序拖放，请检查 OBS 和目标程序是否以相同权限运行。通常两者都以普通用户启动即可。

## 目录和输出模式

窗口显示「设置 → 输出」中当前配置使用的录制根目录。路径可以选中复制，鼠标悬停可查看完整路径。切换配置或在设置里应用更改后，窗口约半秒内刷新。如果文件名格式含有子目录，实际文件还会按该格式分层保存。

插件支持简单输出、高级标准输出和自定义 FFmpeg 文件输出。更改只影响当前模式。录制、暂停录制或运行回放缓存时，更改按钮会暂时禁用。FFmpeg 输出到网址时没有本地目录可选。

选定新目录时会创建并自动移除一个临时文件以检查写入权限。插件通过 OBS 配置接口保存更改，并在配置文件旁保留 basic.ini.bak。保存失败时会尝试恢复原值并提示。

## 手动安装或卸载

安装包已包含编译好的 DLL。关闭 OBS，将压缩包中的整个 recording-path-dock 文件夹复制到以下目录。

    %ProgramData%\obs-studio\plugins\

复制后应存在以下文件。

    %ProgramData%\obs-studio\plugins\recording-path-dock\bin\64bit\recording-path-dock.dll

卸载时关闭 OBS，删除上面单独的 recording-path-dock 文件夹即可。已设置的录制目录会保留。便携模式不扫描此目录。

## 从源码构建

需要 Visual Studio 2022 的 x64 C++ 工具、Windows SDK、[OBS 32.2.2 源码](https://github.com/obsproject/obs-studio/tree/32.2.2) 和 Qt 6.11.1 的 MSVC 2022 x64 开发文件。将下面的路径替换为本地路径，在 x64 Developer PowerShell 中从项目根目录执行。

```powershell
.\build.ps1 -ObsSource 'D:\src\obs-studio-32.2.2' -QtRoot 'D:\Qt\6.11.1\msvc2022_64'
```

产物为 build\recording-path-dock.dll。测试使用临时配置文件和本机 obs.dll。测试中有两次故意阻止写入 basic.ini.tmp 的操作，预期会打印两条错误日志，最终应显示 PASS。

```powershell
$obsBin = 'C:\Program Files\obs-studio\bin\64bit'
$env:Path = "$obsBin;$env:Path"
$env:QT_PLUGIN_PATH = $obsBin
$env:QT_QPA_PLATFORM = 'minimal'
.\build.ps1 -ObsSource 'D:\src\obs-studio-32.2.2' -QtRoot 'D:\Qt\6.11.1\msvc2022_64' -Test
```

源码采用 GPL-2.0-or-later 许可证，见 COPYING。
