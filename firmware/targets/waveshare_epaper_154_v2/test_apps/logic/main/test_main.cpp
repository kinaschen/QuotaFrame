#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "unity.h"
#include "unity_test_runner.h"
extern "C" void app_main() {
    UNITY_BEGIN();
    unity_run_all_tests();
    UNITY_END();
    for (;;) vTaskDelay(portMAX_DELAY);
}
