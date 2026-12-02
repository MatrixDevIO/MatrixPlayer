# Changelog

## v1.0.1 (2026-12-02)

### 重点更新

- **窗口状态机重构**：统一为 `Normal / Maximized / FullScreen` 枚举，退出全屏恢复到进入前状态；最大化还原几何、标题栏图标与实际状态保持一致。
- **窗口圆角**：普通窗口使用 DWM 12px 圆角并关闭系统亮色描边；最大化 / 全屏自动切换为方角。
- **播放列表折叠手柄**：改为浮动层，不参与布局、不挤压视频；展开时贴面板左边界，折叠时贴窗口右侧内缘，箭头透明无底板。
- **控制栏按钮**：统一半透明渐变悬停反馈（140ms 淡入淡出，按压更深）；播放键与倍速按钮改为透明文字/图标风格。
- **打开文件对话框**：行高、面包屑、空目录提示与主次按钮视觉修正。
- **版本信息**：exe 资源版本、标题栏 `v1.0.1`、设置面板关于信息、安装器与安装包文件名统一为 1.0.1。

### 产物

| 文件 | 说明 |
| --- | --- |
| `dist/MatrixPlayer/` | 绿色版目录（免安装，直接运行 `MatrixPlayer.exe`） |
| `dist/MatrixPlayer-1.0.1-win64.zip` | 绿色版压缩包 |
| `dist/MatrixPlayer-Setup-1.0.1.exe` | Windows 安装包（NSIS，支持 `/S` 静默安装） |
| `dist/SHA256SUMS-1.0.1.txt` | 产物校验值 |

### 发布信息（待执行）

- 建议 Tag：`v1.0.1`
- 远程仓库：`https://github.com/MatrixDevIO/MatrixPlayer.git`（已存在，分支 `main`）
- 远程现状：已存在 `1.0.0`、`1.0.1` 两个不带 `v` 前缀的 tag；`v1.0.1` 尚未创建。
- 发布前需先提交当前工作区改动（ControlBar / MainWindow / app.rc / 截图 / CHANGELOG），再创建并推送 tag。
- 需要用户提供 GitHub 写权限认证：
  - 方式 A：安装 GitHub CLI 并执行 `gh auth login`；
  - 方式 B：提供 Personal Access Token（classic 需 `repo`；fine-grained 需 Contents 读写 + Metadata 读）。

