# main 模块说明

## 模块职责

`main` 模块只保留最小启动入口，不承载具体业务逻辑，也不直接操作硬件。

当前职责只有一项：

- 在 `app_main()` 中调用应用编排层启动接口

## 当前文件

- `main/app_main.c`
- `main/CMakeLists.txt`

## 当前实现

`app_main()` 只做一件事：

- 调用 `app_controller_start()`

这符合当前项目规范中“`main/` 只保留最小启动逻辑”的要求。

## 依赖关系

- 依赖 `app` 组件
- 不应直接依赖 `service`、`drivers`、`bsp`

## 后续开发建议

- 不要把串口解析、任务创建、控制算法直接写进 `main`
- 如果后面增加系统初始化流程，也优先放入 `app` 层统一编排
