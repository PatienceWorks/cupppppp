idf_component_register(
    SRCS "posture_service.c" "heart_rate_service.c" "posture_display_service.c"
    INCLUDE_DIRS "include"
    REQUIRES bsp drivers
)
