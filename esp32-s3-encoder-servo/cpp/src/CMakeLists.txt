# Одна прошивка на завдання: тека збирання .pio/build/<env> дає ім'я файлу src/<env>.c
get_filename_component(TASK ${CMAKE_BINARY_DIR} NAME)
idf_component_register(SRCS "${TASK}.c" REQUIRES esp_driver_gpio esp_driver_ledc esp_adc esp_timer)
