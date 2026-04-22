idf_component_register(
    SRCS "src/mb_master.c"
    INCLUDE_DIRS "include"
    REQUIRES esp-modbus driver json_utils time_utils
)
