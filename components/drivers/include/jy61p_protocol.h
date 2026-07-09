#ifndef JY61P_PROTOCOL_H
#define JY61P_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* JY61P 普通数据帧固定 11 字节：0x55、类型、8 字节数据、1 字节校验和。 */
#define JY61P_PROTOCOL_FRAME_HEADER                 0x55U
#define JY61P_PROTOCOL_FRAME_LENGTH                 11U
#define JY61P_PROTOCOL_COMMAND_LENGTH               5U
#define JY61P_PROTOCOL_REGISTER_RESPONSE_LENGTH     21U

/* 帧类型。0x51/0x52/0x53 分别对应加速度、角速度、角度。 */
#define JY61P_PROTOCOL_TYPE_ACCELERATION            0x51U
#define JY61P_PROTOCOL_TYPE_ANGULAR_VELOCITY        0x52U
#define JY61P_PROTOCOL_TYPE_ANGLE                   0x53U
#define JY61P_PROTOCOL_TYPE_READ_REGISTER           0x71U

/* 常用寄存器地址，写寄存器前必须先写 unlock。 */
#define JY61P_PROTOCOL_REGISTER_SAVE                0x00U
#define JY61P_PROTOCOL_REGISTER_OUTPUT_CONTENT      0x02U
#define JY61P_PROTOCOL_REGISTER_READ                0x27U
#define JY61P_PROTOCOL_REGISTER_UNLOCK              0x69U
#define JY61P_PROTOCOL_UNLOCK_VALUE                 0xB588U

/*
 * 解析后的姿态数据。
 *
 * has_xxx_data 用来说明对应数据是否已经收到过。
 * 因为 JY61P 会分成多种帧输出，某次读取可能只更新角度，下一次才更新加速度。
 */
typedef struct {
    float accel_x_g;
    float accel_y_g;
    float accel_z_g;
    bool has_accel_data;
    int64_t accel_timestamp_us;
    float gyro_x_dps;
    float gyro_y_dps;
    float gyro_z_dps;
    bool has_gyro_data;
    int64_t gyro_timestamp_us;
    float roll_deg;
    float pitch_deg;
    float yaw_deg;
    bool has_angle_data;
    int64_t angle_timestamp_us;
    float temperature_c;
    int64_t timestamp_us;
    bool is_data_valid;
    uint8_t last_frame_type;
} jy61p_protocol_data_t;

/* 协议解析器保存当前收包进度和最近一次解析成功的数据。 */
typedef struct {
    uint8_t frame_buffer[JY61P_PROTOCOL_FRAME_LENGTH];
    size_t frame_index;
    jy61p_protocol_data_t latest_data;
} jy61p_protocol_parser_t;

void jy61p_protocol_parser_init(jy61p_protocol_parser_t *parser);
void jy61p_protocol_reset_data_valid(jy61p_protocol_parser_t *parser);
const jy61p_protocol_data_t *jy61p_protocol_get_latest_data(const jy61p_protocol_parser_t *parser);
bool jy61p_protocol_consume_byte(
    jy61p_protocol_parser_t *parser,
    uint8_t data_byte,
    int64_t timestamp_us);
bool jy61p_protocol_validate_checksum(const uint8_t *frame, size_t frame_length);
bool jy61p_protocol_parse_register_response(
    const uint8_t frame[JY61P_PROTOCOL_REGISTER_RESPONSE_LENGTH],
    uint8_t expected_start_register,
    uint16_t values[4]);
size_t jy61p_protocol_build_write_register_command(
    uint8_t register_address,
    uint16_t register_value,
    uint8_t command[JY61P_PROTOCOL_COMMAND_LENGTH]);
size_t jy61p_protocol_build_read_register_command(
    uint8_t start_register,
    uint8_t command[JY61P_PROTOCOL_COMMAND_LENGTH]);

#endif /* JY61P_PROTOCOL_H */
