# app 模块说明

## 模块职责

`app` 模块负责应用级编排，是系统启动流程的总控层。

当前职责：

- 启动姿态采集服务
- 启动姿态显示服务
- 统一处理应用启动阶段的错误返回

## 当前文件

- `components/app/app_controller.c`
- `components/app/include/app_controller.h`
- `components/app/CMakeLists.txt`

## 对外接口

- `esp_err_t app_controller_start(void);`

## 当前启动流程

当前 `app_controller_start()` 的执行顺序如下：

1. 调用 `posture_service_init()`
2. 调用 `posture_service_start()`
3. 调用 `posture_display_service_init()`
4. 调用 `posture_display_service_start()`
5. 输出启动成功日志

## 依赖关系

- 直接依赖 `service`
- 不直接依赖 `drivers`
- 不直接依赖 `bsp`

这种依赖方向符合“应用层负责编排，服务层负责业务，驱动层负责硬件”的结构要求。

## 后续开发建议

- 如果后面要增加防抖控制、模式切换、故障恢复，也优先收口到 `app_controller`
- 建议把系统启动顺序继续扩展成明确的初始化步骤，避免多个功能各自启动、互相耦合
