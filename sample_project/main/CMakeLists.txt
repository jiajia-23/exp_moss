# 让 CMake 像吸尘器一样，自动把 main 文件夹下所有的 .c 文件都抓过来编译
# 让 CMake 像吸尘器一样，自动把 main 文件夹下所有的 .c 文件都抓过来编译
file(GLOB_RECURSE srcs "*.c")

idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS "."
                       REQUIRES BSP nvs_flash esp_wifi esp_event esp_http_server json
                                fatfs sdmmc esp_driver_spi)

# # 1. 规定最低版本
# cmake_minimum_required(VERSION 3.16)

# # 2. 显式声明你的自定义库文件夹（虽然叫 components 会自动扫描，但写上更严谨，方便以后扩展）
# set(EXTRA_COMPONENT_DIRS "components")

# # 3. 引入 ESP-IDF 构建系统
# include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# # 4. 赋予你的硬件项目一个真正的灵魂命名！
# project(moss_ai_system)