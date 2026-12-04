add_library(pal_i2c_port STATIC pal_i2c_stm32.c)
target_include_directories(pal_i2c_port PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pal_i2c_port PUBLIC pal_i2c_contract bsp stm32cubemx)
