add_executable(test_pal_i2c test_pal_i2c.c)
target_link_libraries(test_pal_i2c PRIVATE pal_i2c)
add_test(NAME pal_i2c COMMAND test_pal_i2c)
