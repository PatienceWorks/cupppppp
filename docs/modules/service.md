# service 模块说明

## 模块职责

`service` 模块负责承接业务逻辑，对驱动层做组合和封装，不直接暴露底层协议细节给应用层。

当前服务：

- `posture_service`
- `posture_display_service`

## 当前文件

- `components/service/include/posture_service.h`
- `components/service/posture_service.c`
- `components/service/include/posture_display_service.h`
- `components/service/posture_display_service.c`
- `components/service/CMakeLists.txt`

## posture_service 职责

- 初始化姿态传感器驱动
- 创建后台采集任务
- 缓存最新一份姿态数据
- 对上层提供统一的姿态读取接口

## posture_service 对外接口

- `esp_err_t posture_service_init(void);`
- `esp_err_t posture_service_start(void);`
- `esp_err_t posture_service_get_data(posture_service_data_t *data);`

## posture_service 当前运行方式

启动后会创建 `posture_task` 任务，循环执行以下动作：

1. 调用 `jy61p_driver_read()` 读取一组有效姿态数据
2. 将结果写入模块内部缓存
3. 每 `500 ms` 输出一次姿态日志

## posture_service 当前缓存内容

- 加速度 `accel_x_g / accel_y_g / accel_z_g`
- 角速度 `gyro_x_dps / gyro_y_dps / gyro_z_dps`
- 姿态角 `roll_deg / pitch_deg / yaw_deg`
- 温度 `temperature_c`
- 时间戳 `timestamp_us`
- 有效标记 `is_data_valid`
- 数据来源标记 `has_accel_data / has_gyro_data / has_angle_data`

## posture_service 并发处理

- 当前通过 `portMUX_TYPE` 临界区保护最新姿态数据
- 读取接口会在数据无效时返回 `ESP_ERR_INVALID_STATE`

## posture_display_service 职责

- 初始化 OLED 显示驱动
- 周期性读取姿态服务输出的数据
- 将 `roll / pitch / yaw` 角度显示到屏幕上

## posture_display_service 对外接口

- `esp_err_t posture_display_service_init(void);`
- `esp_err_t posture_display_service_start(void);`

## posture_display_service 当前运行方式

启动后会创建显示任务，按固定周期执行以下动作：

1. 调用 `posture_service_get_data()`
2. 将 `R / P / Y` 角度格式化成字符串
3. 刷新 OLED 显示

## posture_display_service 当前特点

- 默认每 `200 ms` 刷新一次显示
- 当前屏幕显示内容聚焦姿态角，不显示原始加速度和角速度
- 如果还没收到角度帧，屏幕会显示 `WAIT JY61P / CHECK UART / NO ANGLE`
- 如果屏幕一直停留在等待状态，优先检查 JY61P 的 `TX/RX` 是否交叉接线、`GND` 是否共地、波特率是否与 `board_config.h` 一致

## 依赖关系

- 依赖 `bsp`
- 依赖 `drivers`

## 后续开发建议

- 如果后面要增加姿态滤波、静止检测、跌倒判断，优先继续收敛到 `service` 层
- 如果后面需要多个任务共享姿态数据，可以考虑增加事件通知或队列，而不是让每个任务都直接读驱动
- 如果后面需要切屏、菜单或更多显示内容，可以再抽出独立的 `display_service`
