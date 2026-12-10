# gxde-clipboard

`gxde-clipboard`（原 `dde-clipboard`）是 GXDE OS 的剪贴板管理组件，基于 Qt 6、Qt Quick、[GXTK7](https://github.com/GXDE-OS/GXTK7)（`QtQuick.Controls.Gxde`）与 [gxde-bernese](https://github.com/GXDE-OS/gxde-bernese) 构建。

## 主要特性

- 提供原生 `org.gxde.Clipboard1`（`/org/gxde/Clipboard1`）D-Bus 接口，并完整保留 `org.deepin.dde.Clipboard1`（`/org/deepin/dde/Clipboard1`）兼容接口（`Toggle`、`Show`、`Hide`、`IsShown`、`clipboardVisible`、`clipboardVisibleChanged`）及 `/usr/bin/dde-clipboard` 兼容软链
- 兼容 `gxde-clipboard-daemon`（`org.deepin.dde.ClipboardLoader1`）并支持直接监听 `QClipboard` 回退
- 支持纯文本、HTML 富文本、图片（缩略图预览与原图回写）及单/多文件记录
- 支持去重、置顶/取消置顶分组排序、列表内拖拽调整顺序、拖出条目直接粘贴到外部窗口/输入框（系统级 `QDrag` + 完整 `QMimeData`）、双击选中替换当前剪贴板、关键词搜索与类型筛选、长文本展开/收起、单条删除、清空及完整键盘导航
- 通过 `gxde-bernese` 原生支持贴边抽屉定位与窗口背景模糊

## 抽屉主题

剪贴板抽屉与控制中心一样，默认使用深色主题。运行 `gxde-clipboard --theme light` 可使用浅色主题，`--theme auto` 则会跟随系统主题变化。

显式指定的 `--theme` 优先级最高，其次是 `GXDE_CLIPBOARD_THEME` 环境变量，最后是兼容旧版的 `DDE_CLIPBOARD_THEME`。三者均接受 `dark`、`light` 或 `auto`。

## 依赖

### 编译依赖

- CMake >= 3.20
- Qt 6（`Core`、`Gui`、`Qml`、`Quick`、`QuickControls2`、`DBus`、`Test`）与 `lrelease`（`qt6-l10n-tools`）
- `libgxde-bernese-qt6-dev`（`GxdeBerneseQt6` >= 0.1.1）
- `libwayland-dev`

### 运行依赖

- `qml6-module-qtquick-controls-gxde`（GXTK7）
- `libgxde-bernese-qt6-0`

完整依赖列表请参见 `debian/control` 与 `arch/PKGBUILD`。

## 构建与安装

```bash
cmake -B build -G Ninja -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build
```

## 开源许可证

`gxde-clipboard` 在 [GPL-3.0-or-later](LICENSE) 许可下发布。
