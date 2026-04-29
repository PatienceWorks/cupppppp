# drivers 模块说明

## 模块职责

`drivers` 模块负责直接和硬件外设或芯片协议打交道，对上层提供统一的初始化、读写或控制接口。

当前包含三个驱动：

- `servo_driver`
- `jy61p_driver`
- `ssd1306_oled_driver`

## 当前文件

- `components/drivers/include/servo_driver.h`
- `components/drivers/servo_driver.c`
- `components/drivers/include/jy61p_driver.h`
- `components/drivers/jy61p_driver.c`
- `components/drivers/include/ssd1306_oled_driver.h`
- `components/drivers/ssd1306_oled_driver.c`
- `components/drivers/CMakeLists.txt`

## servo_driver

### 职责

- 使用 `MCPWM` 驱动舵机
- 将角度映射为脉宽

### 对外接口

- `esp_err_t servo_driver_init(const servo_driver_config_t *config);`
- `esp_err_t servo_driver_set_angle(uint32_t angle_deg);`

### 当前特点

- 支持角度到脉宽换算
- 初始化阶段会创建 `timer / operator / comparator / generator`
- 初始化失败时会按逆序释放已申请资源
- 当前驱动已经保留，但暂未在应用启动流程中使用

## jy61p_driver

### 职责

- 初始化 JY61P 使用的 UART
- 按维特标准协议解析串口数据帧
- 输出最新一组加速度、角速度、欧拉角和温度数据

### 对外接口

- `esp_err_t jy61p_driver_init(const jy61p_driver_config_t *config);`
- `esp_err_t jy61p_driver_read(jy61p_driver_data_t *data, uint32_t timeout_ms);`

### 当前协议实现

- 帧头：`0x55`
- 帧长：`11` 字节
- 支持帧类型：
  - `0x51`：加速度、温度
  - `0x52`：角速度
  - `0x53`：角度

### 当前数据换算

- 加速度量程按 `16g`
- 角速度量程按 `2000 dps`
- 角度量程按 `180 deg`
- 温度按 `raw / 100.0f`

### 当前实现特点

- 使用字节流状态机拼帧
- 做了帧头、类型、校验和检查
- 任意一种合法帧到达后都会立即刷新对应缓存
- 只要收到过 `0x53` 角度帧，`roll / pitch / yaw` 就可以对上层生效
- 如果模块当前只输出角度帧，不会再因为缺少 `0x51 / 0x52` 而一直显示 0

## ssd1306_oled_driver

### 职责

- 初始化 `SSD1306` OLED 屏幕
- 维护 `128x64` 显存缓冲区
- 提供清屏、写字符串、刷新显示接口

### 对外接口

- `esp_err_t ssd1306_oled_driver_init(const ssd1306_oled_driver_config_t *config);`
- `esp_err_t ssd1306_oled_driver_clear(void);`
- `esp_err_t ssd1306_oled_driver_draw_string(uint8_t x, uint8_t page, const char *text);`
- `esp_err_t ssd1306_oled_driver_refresh(void);`

### 当前实现特点

- 使用 `I2C` 通信
- 默认支持 `SSD1306 128x64`
- 采用页寻址方式刷新整屏
- 当前内置的是最小字符集，足够显示 `R/P/Y` 和角度数字

### 当前限制

- 暂未实现通用字体库
- 暂未实现图标、像素点、线条和中文显示

## 依赖关系

- 依赖 ESP-IDF `driver`
- `jy61p_driver` 额外依赖 `esp_timer`

## 后续开发建议

- 如果要支持设置输出频率、校准、保存参数，可以在 `jy61p_driver` 增加写命令接口
- 如果舵机功能后面要继续使用，建议为 `servo_driver` 单独补一份 service 层，而不是从 app 层直接调用
- 如果后面显示内容复杂起来，建议把 `ssd1306_oled_driver` 升级成支持字体库和图形接口的版本
