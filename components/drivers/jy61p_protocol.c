#include "jy61p_protocol.h"

#include <string.h>

#define JY61P_ACCELERATION_FULL_SCALE_G    16.0f
#define JY61P_GYRO_FULL_SCALE_DPS          2000.0f
#define JY61P_ANGLE_FULL_SCALE_DEG         180.0f
#define JY61P_RAW_DATA_SCALE               32768.0f

static bool jy61p_protocol_is_supported_type(uint8_t frame_type)
{
    return (frame_type == JY61P_PROTOCOL_TYPE_ACCELERATION) ||
           (frame_type == JY61P_PROTOCOL_TYPE_ANGULAR_VELOCITY) ||
           (frame_type == JY61P_PROTOCOL_TYPE_ANGLE);
}

static int16_t jy61p_protocol_decode_int16(uint8_t low_byte, uint8_t high_byte)
{
    return (int16_t)(((uint16_t)high_byte << 8U) | (uint16_t)low_byte);
}

static void jy61p_protocol_parse_frame(
    jy61p_protocol_parser_t *parser,
    const uint8_t *frame,
    int64_t timestamp_us)
{
    int16_t raw_data_1 = jy61p_protocol_decode_int16(frame[2], frame[3]);
    int16_t raw_data_2 = jy61p_protocol_decode_int16(frame[4], frame[5]);
    int16_t raw_data_3 = jy61p_protocol_decode_int16(frame[6], frame[7]);
    int16_t raw_data_4 = jy61p_protocol_decode_int16(frame[8], frame[9]);

    switch (frame[1]) {
        case JY61P_PROTOCOL_TYPE_ACCELERATION:
            parser->latest_data.accel_x_g =
                ((float)raw_data_1 / JY61P_RAW_DATA_SCALE) * JY61P_ACCELERATION_FULL_SCALE_G;
            parser->latest_data.accel_y_g =
                ((float)raw_data_2 / JY61P_RAW_DATA_SCALE) * JY61P_ACCELERATION_FULL_SCALE_G;
            parser->latest_data.accel_z_g =
                ((float)raw_data_3 / JY61P_RAW_DATA_SCALE) * JY61P_ACCELERATION_FULL_SCALE_G;
            parser->latest_data.has_accel_data = true;
            parser->latest_data.accel_timestamp_us = timestamp_us;
            parser->latest_data.temperature_c = (float)raw_data_4 / 100.0f;
            parser->latest_data.last_frame_type = JY61P_PROTOCOL_TYPE_ACCELERATION;
            break;

        case JY61P_PROTOCOL_TYPE_ANGULAR_VELOCITY:
            parser->latest_data.gyro_x_dps =
                ((float)raw_data_1 / JY61P_RAW_DATA_SCALE) * JY61P_GYRO_FULL_SCALE_DPS;
            parser->latest_data.gyro_y_dps =
                ((float)raw_data_2 / JY61P_RAW_DATA_SCALE) * JY61P_GYRO_FULL_SCALE_DPS;
            parser->latest_data.gyro_z_dps =
                ((float)raw_data_3 / JY61P_RAW_DATA_SCALE) * JY61P_GYRO_FULL_SCALE_DPS;
            parser->latest_data.has_gyro_data = true;
            parser->latest_data.gyro_timestamp_us = timestamp_us;
            parser->latest_data.last_frame_type = JY61P_PROTOCOL_TYPE_ANGULAR_VELOCITY;
            break;

        case JY61P_PROTOCOL_TYPE_ANGLE:
            parser->latest_data.roll_deg =
                ((float)raw_data_1 / JY61P_RAW_DATA_SCALE) * JY61P_ANGLE_FULL_SCALE_DEG;
            parser->latest_data.pitch_deg =
                ((float)raw_data_2 / JY61P_RAW_DATA_SCALE) * JY61P_ANGLE_FULL_SCALE_DEG;
            parser->latest_data.yaw_deg =
                ((float)raw_data_3 / JY61P_RAW_DATA_SCALE) * JY61P_ANGLE_FULL_SCALE_DEG;
            parser->latest_data.has_angle_data = true;
            parser->latest_data.angle_timestamp_us = timestamp_us;
            parser->latest_data.last_frame_type = JY61P_PROTOCOL_TYPE_ANGLE;
            break;

        default:
            break;
    }

    parser->latest_data.timestamp_us = timestamp_us;
    parser->latest_data.is_data_valid = true;
}

void jy61p_protocol_parser_init(jy61p_protocol_parser_t *parser)
{
    if (parser == NULL) {
        return;
    }

    memset(parser, 0, sizeof(*parser));
}

void jy61p_protocol_reset_data_valid(jy61p_protocol_parser_t *parser)
{
    if (parser == NULL) {
        return;
    }

    parser->latest_data.is_data_valid = false;
}

const jy61p_protocol_data_t *jy61p_protocol_get_latest_data(const jy61p_protocol_parser_t *parser)
{
    if (parser == NULL) {
        return NULL;
    }

    return &parser->latest_data;
}

bool jy61p_protocol_validate_checksum(const uint8_t *frame, size_t frame_length)
{
    uint8_t checksum = 0U;
    size_t index = 0U;

    if ((frame == NULL) || (frame_length < 2U)) {
        return false;
    }

    for (index = 0U; index < (frame_length - 1U); index++) {
        checksum = (uint8_t)(checksum + frame[index]);
    }

    return checksum == frame[frame_length - 1U];
}

bool jy61p_protocol_consume_byte(
    jy61p_protocol_parser_t *parser,
    uint8_t data_byte,
    int64_t timestamp_us)
{
    if (parser == NULL) {
        return false;
    }

    if (parser->frame_index == 0U) {
        if (data_byte == JY61P_PROTOCOL_FRAME_HEADER) {
            parser->frame_buffer[parser->frame_index++] = data_byte;
        }
        return false;
    }

    if ((parser->frame_index == 1U) && !jy61p_protocol_is_supported_type(data_byte)) {
        if (data_byte == JY61P_PROTOCOL_FRAME_HEADER) {
            parser->frame_buffer[0] = data_byte;
            parser->frame_index = 1U;
        } else {
            parser->frame_index = 0U;
        }
        return false;
    }

    parser->frame_buffer[parser->frame_index++] = data_byte;
    if (parser->frame_index < JY61P_PROTOCOL_FRAME_LENGTH) {
        return false;
    }

    parser->frame_index = 0U;
    if (!jy61p_protocol_validate_checksum(parser->frame_buffer, JY61P_PROTOCOL_FRAME_LENGTH)) {
        return false;
    }

    jy61p_protocol_parse_frame(parser, parser->frame_buffer, timestamp_us);
    return parser->latest_data.is_data_valid;
}

bool jy61p_protocol_parse_register_response(
    const uint8_t frame[JY61P_PROTOCOL_REGISTER_RESPONSE_LENGTH],
    uint8_t expected_start_register,
    uint16_t values[4])
{
    if ((frame == NULL) || (values == NULL)) {
        return false;
    }

    if (!jy61p_protocol_validate_checksum(frame, JY61P_PROTOCOL_REGISTER_RESPONSE_LENGTH)) {
        return false;
    }

    if ((frame[0] != JY61P_PROTOCOL_FRAME_HEADER) ||
        (frame[1] != JY61P_PROTOCOL_TYPE_READ_REGISTER) ||
        (frame[2] != expected_start_register)) {
        return false;
    }

    values[0] = (uint16_t)(((uint16_t)frame[5] << 8U) | frame[4]);
    values[1] = (uint16_t)(((uint16_t)frame[7] << 8U) | frame[6]);
    values[2] = (uint16_t)(((uint16_t)frame[9] << 8U) | frame[8]);
    values[3] = (uint16_t)(((uint16_t)frame[11] << 8U) | frame[10]);
    return true;
}

size_t jy61p_protocol_build_write_register_command(
    uint8_t register_address,
    uint16_t register_value,
    uint8_t command[JY61P_PROTOCOL_COMMAND_LENGTH])
{
    if (command == NULL) {
        return 0U;
    }

    command[0] = 0xFFU;
    command[1] = 0xAAU;
    command[2] = register_address;
    command[3] = (uint8_t)(register_value & 0x00FFU);
    command[4] = (uint8_t)((register_value >> 8U) & 0x00FFU);
    return JY61P_PROTOCOL_COMMAND_LENGTH;
}

size_t jy61p_protocol_build_read_register_command(
    uint8_t start_register,
    uint8_t command[JY61P_PROTOCOL_COMMAND_LENGTH])
{
    if (command == NULL) {
        return 0U;
    }

    command[0] = 0xFFU;
    command[1] = 0xAAU;
    command[2] = JY61P_PROTOCOL_REGISTER_READ;
    command[3] = start_register;
    command[4] = 0x00U;
    return JY61P_PROTOCOL_COMMAND_LENGTH;
}
