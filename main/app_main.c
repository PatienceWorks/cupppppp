#include "app_controller.h"

#include "esp_err.h"

/*
 * app_main() 是 ESP-IDF 程序的入口函数，类似普通 C 程序里的 main()。
 *
 * 这里不直接写业务逻辑，而是把启动流程交给 app_controller_start()。
 * 这样做的好处是：入口保持简单，真正的模块启动顺序集中放在 app 组件里维护。
 */
void app_main(void)
{
    /*
     * ESP_ERROR_CHECK 会检查返回值是否为 ESP_OK。
     * 如果启动失败，它会打印错误并停止程序，方便调试早期硬件/驱动问题。
     */
    ESP_ERROR_CHECK(app_controller_start());
}
