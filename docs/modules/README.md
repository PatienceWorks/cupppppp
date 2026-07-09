# 模块文档索引

本目录用于记录当前项目各模块的重要信息，方便后续开发、联调和重构时快速定位职责边界。

当前模块文档如下：

- `main.md`：入口层说明
- `app.md`：应用编排层说明
- `bsp.md`：板级配置层说明
- `drivers.md`：设备驱动层说明
- `service.md`：业务服务层说明
- `hardware_wiring.md`：硬件接线说明
- `toolchain.md`：本机工具链与构建入口说明

具体模块的“自己写驱动、自己调用”开发流程文档已移动到项目根目录下的 `模块开发文档` 文件夹：

- `模块开发文档/posture_service_development.md`
- `模块开发文档/heart_rate_service_development.md`
- `模块开发文档/posture_display_service_development.md`

建议阅读顺序：

1. `main.md`
2. `app.md`
3. `service.md`
4. `drivers.md`
5. `bsp.md`
6. `hardware_wiring.md`
7. `toolchain.md`

这样可以按“入口 -> 编排 -> 服务 -> 驱动 -> 硬件配置”的方向理解整个工程。
