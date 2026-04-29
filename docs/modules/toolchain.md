# 本机工具链说明

本文档记录当前项目在这台 Windows 开发机上的 ESP-IDF 工具链入口，避免每次开终端都手动配置环境变量。

## 当前工具链信息

- ESP-IDF 路径：`F:\esp32\Espressif\frameworks\esp-idf-v5.1.2`
- 目标芯片：`esp32s3`
- 串口：`COM14`
- 推荐入口脚本：`tools/enter_idf_env.ps1`
- 推荐构建脚本：`tools/idf_task.ps1`

## 为什么单独做项目脚本

当前这台机器原始终端环境有两个会影响构建的问题：

- 默认 PowerShell 会话里没有自动导入 ESP-IDF 环境，直接执行 `idf.py` 会失败
- 当前构建缓存里启用了 `ccache`，而本机 `Git\usr\bin\sh.exe` 会导致 Windows 下构建异常

项目内脚本已经做了下面几件事：

- 自动加载本机 ESP-IDF 环境
- 固定 `IDF_TARGET=esp32s3`
- 从 `PATH` 中移除容易干扰构建的 `Git\usr\bin`
- 在构建前执行 `idf.py reconfigure -DCCACHE_ENABLE=0`
- 为当前项目会话设置 `CCACHE_DISABLE=1`

## 使用方式

### 1. 打开带 ESP-IDF 环境的终端

在 VS Code 中选择终端配置文件：

- `ESP-IDF (project)`

或者手工执行：

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\idf_task.ps1 build
```

### 2. 常用 VS Code 任务

当前已配置以下任务：

- `ESP-IDF: Build`
- `ESP-IDF: Flash`
- `ESP-IDF: Monitor`
- `ESP-IDF: Reconfigure`

### 3. 命令行直接使用

```powershell
.\tools\idf_task.ps1 build
.\tools\idf_task.ps1 -p COM14 flash
.\tools\idf_task.ps1 -p COM14 monitor
```

## 如果后面迁移开发机

优先修改以下位置：

- `.vscode/settings.json` 中的 `idf.currentSetup`
- `.vscode/settings.json` 中的 `idf.portWin`
- `tools/enter_idf_env.ps1` 中默认的 `IdfPath`
- `.vscode/c_cpp_properties.json` 中的 `compilerPath`

## 维护约定

- 如果重新安装 ESP-IDF 或更换版本，先更新脚本和文档，再重新构建
- 如果后面确认本机 `ccache` 可以稳定使用，再考虑恢复 `CCACHE_ENABLE`
- 如果串口从 `COM14` 变化，文档、VS Code 设置和烧录任务要一起更新
