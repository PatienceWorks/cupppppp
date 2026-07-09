idf_component_register(
    SRCS "audio_i2s_player.c" "tts_sample_data.c" "tts_test_service.c" "posture_service.c" "heart_rate_service.c" "posture_display_service.c" "speaker_test_service.c"
    INCLUDE_DIRS "include"
    REQUIRES bsp drivers
)
