/**
 * @file petelib_packet.c
 * @brief Packet writer / reader, datagram batches and the reliable message
 * channel (declared in petelib_net.h).
 */

#include "petelib_net.h"

#include <math.h>
#include <string.h>

#define PLIB_PACKET_UNIT_STEPS 255.0f
#define PLIB_PACKET_SIGNED_STEPS 127.0f
#define PLIB_PACKET_ANGLE_STEPS 65535.0f
#define PLIB_PACKET_FULL_TURN (2.0f * PI)
#define PLIB_PACKET_END 0u

/* ========================================================================== */
/* Writer                                                                     */
/* ========================================================================== */

static float clampf(const float value, const float low, const float high)
{
    return value < low ? low : (value > high ? high : value);
}

void plib_writer_init(plib_writer_t *const writer, unsigned char *const buffer, const int capacity)
{
    writer->data = buffer;
    writer->size = 0;
    writer->capacity = capacity;
    writer->overflow = false;
}

void plib_write_bytes(plib_writer_t *const writer, const void *const bytes, const int count)
{
    if (count <= 0)
    {
        return;
    }
    if (writer->size + count > writer->capacity)
    {
        writer->overflow = true;
        return;
    }
    memcpy(writer->data + writer->size, bytes, (size_t)count);
    writer->size += count;
}

void plib_write_u8(plib_writer_t *const writer, const unsigned int value)
{
    const unsigned char byte = (unsigned char)(value & 0xFFu);
    plib_write_bytes(writer, &byte, 1);
}

void plib_write_u16(plib_writer_t *const writer, const unsigned int value)
{
    const unsigned char bytes[2] =
    {
        (unsigned char)(value & 0xFFu),
                                     (unsigned char)((value >> 8) & 0xFFu)
                                     }
                                     ;
    plib_write_bytes(writer, bytes, 2);
}

void plib_write_u32(plib_writer_t *const writer, const unsigned int value)
{
    const unsigned char bytes[4] =
    {
        (unsigned char)(value & 0xFFu),
                                     (unsigned char)((value >> 8) & 0xFFu),
                                     (unsigned char)((value >> 16) & 0xFFu),
                                     (unsigned char)((value >> 24) & 0xFFu)
                                     }
                                     ;
    plib_write_bytes(writer, bytes, 4);
}

void plib_write_i8(plib_writer_t *const writer, const int value)
{
    const int clamped = value < -128 ? -128 : (value > 127 ? 127 : value);
    plib_write_u8(writer, (unsigned int)(clamped & 0xFF));
}

void plib_write_i16(plib_writer_t *const writer, const int value)
{
    const int clamped = value < -32768 ? -32768 : (value > 32767 ? 32767 : value);
    plib_write_u16(writer, (unsigned int)(clamped & 0xFFFF));
}

void plib_write_f32(plib_writer_t *const writer, const float value)
{
    unsigned int bits;
    memcpy(&bits, &value, sizeof(bits));
    plib_write_u32(writer, bits);
}

void plib_write_unit(plib_writer_t *const writer, const float value, const float max_value)
{
    const float t = max_value > 0.0f ? value / max_value : 0.0f;
    plib_write_u8(writer, (unsigned int)(clampf(t, 0.0f, 1.0f) * PLIB_PACKET_UNIT_STEPS + 0.5f));
}

void plib_write_signed(plib_writer_t *const writer, const float value, const float max_value)
{
    const float t = max_value > 0.0f ? value / max_value : 0.0f;
    plib_write_i8(writer, (int)lroundf(clampf(t, -1.0f, 1.0f) * PLIB_PACKET_SIGNED_STEPS));
}

void plib_write_angle(plib_writer_t *const writer, const float radians)
{
    float t = fmodf(radians, PLIB_PACKET_FULL_TURN);
    if (t < 0.0f)
    {
        t += PLIB_PACKET_FULL_TURN;
    }
    plib_write_u16(writer, (unsigned int)(t / PLIB_PACKET_FULL_TURN * PLIB_PACKET_ANGLE_STEPS + 0.5f));
}

void plib_write_vec3(plib_writer_t *const writer, const Vector3 value)
{
    plib_write_f32(writer, value.x);
    plib_write_f32(writer, value.y);
    plib_write_f32(writer, value.z);
}

void plib_write_vec3_fixed(plib_writer_t *const writer, const Vector3 value, const float scale)
{
    plib_write_i16(writer, (int)lroundf(value.x * scale));
    plib_write_i16(writer, (int)lroundf(value.y * scale));
    plib_write_i16(writer, (int)lroundf(value.z * scale));
}

void plib_write_color(plib_writer_t *const writer, const Color color)
{
    const unsigned char bytes[4] =
    {
        color.r, color.g, color.b, color.a
    }
    ;
    plib_write_bytes(writer, bytes, 4);
}

void plib_write_string(plib_writer_t *const writer, const char *const text, const int max_length)
{
    const int limit = max_length < PLIB_PACKET_MAX_STRING ? max_length : PLIB_PACKET_MAX_STRING;
    const size_t length = text != NULL ? strlen(text) : 0u;
    const int count = length > (size_t)limit ? limit : (int)length;
    plib_write_u8(writer, (unsigned int)count);
    plib_write_bytes(writer, text, count);
}

/* ========================================================================== */
/* Reader                                                                     */
/* ========================================================================== */

void plib_reader_init(plib_reader_t *const reader, const unsigned char *const data, const int size)
{
    reader->data = data;
    reader->size = size;
    reader->at = 0;
    reader->overflow = false;
}

const unsigned char *plib_read_take(plib_reader_t *const reader, const int count)
{
    if (count < 0 || reader->at + count > reader->size)
    {
        reader->overflow = true;
        reader->at = reader->size;
        return NULL;
    }
    const unsigned char *const at = reader->data + reader->at;
    reader->at += count;
    return at;
}

unsigned int plib_read_u8(plib_reader_t *const reader)
{
    const unsigned char *const b = plib_read_take(reader, 1);
    return b != NULL ? b[0] : 0u;
}

unsigned int plib_read_u16(plib_reader_t *const reader)
{
    const unsigned char *const b = plib_read_take(reader, 2);
    return b != NULL ? (unsigned int)b[0] | ((unsigned int)b[1] << 8) : 0u;
}

unsigned int plib_read_u32(plib_reader_t *const reader)
{
    const unsigned char *const b = plib_read_take(reader, 4);
    return b != NULL ? (unsigned int)b[0] | ((unsigned int)b[1] << 8) | ((unsigned int)b[2] << 16) |
                           ((unsigned int)b[3] << 24)
                     : 0u;
}

int plib_read_i8(plib_reader_t *const reader)
{
    const unsigned int value = plib_read_u8(reader);
    return value >= 128u ? (int)value - 256 : (int)value;
}

int plib_read_i16(plib_reader_t *const reader)
{
    const unsigned int value = plib_read_u16(reader);
    return value >= 32768u ? (int)value - 65536 : (int)value;
}

float plib_read_f32(plib_reader_t *const reader)
{
    const unsigned int bits = plib_read_u32(reader);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return isfinite(value) ? value : 0.0f;
}

float plib_read_unit(plib_reader_t *const reader, const float max_value)
{
    return (float)plib_read_u8(reader) / PLIB_PACKET_UNIT_STEPS * max_value;
}

float plib_read_signed(plib_reader_t *const reader, const float max_value)
{
    return (float)plib_read_i8(reader) / PLIB_PACKET_SIGNED_STEPS * max_value;
}

float plib_read_angle(plib_reader_t *const reader)
{
    return (float)plib_read_u16(reader) / PLIB_PACKET_ANGLE_STEPS * PLIB_PACKET_FULL_TURN;
}

Vector3 plib_read_vec3(plib_reader_t *const reader)
{
    Vector3 value;
    value.x = plib_read_f32(reader);
    value.y = plib_read_f32(reader);
    value.z = plib_read_f32(reader);
    return value;
}

Vector3 plib_read_vec3_fixed(plib_reader_t *const reader, const float scale)
{
    Vector3 value;
    value.x = (float)plib_read_i16(reader) / scale;
    value.y = (float)plib_read_i16(reader) / scale;
    value.z = (float)plib_read_i16(reader) / scale;
    return value;
}

Color plib_read_color(plib_reader_t *const reader)
{
    Color color;
    color.r = (unsigned char)plib_read_u8(reader);
    color.g = (unsigned char)plib_read_u8(reader);
    color.b = (unsigned char)plib_read_u8(reader);
    color.a = (unsigned char)plib_read_u8(reader);
    return color;
}

void plib_read_string(plib_reader_t *const reader, char *const out, const int out_size)
{
    const int length = (int)plib_read_u8(reader);
    const unsigned char *const bytes = plib_read_take(reader, length);
    const int copy = bytes == NULL ? 0 : (length < out_size - 1 ? length : out_size - 1);
    if (copy > 0)
    {
        memcpy(out, bytes, (size_t)copy);
    }
    if (out_size > 0)
    {
        out[copy] = '\0';
    }
}

/* ========================================================================== */
/* Batch                                                                      */
/* ========================================================================== */

static void start_datagram(plib_batch_t *const batch)
{
    plib_writer_init(&batch->packet, batch->buffer, batch->capacity);
    plib_write_bytes(&batch->packet, batch->header, batch->header_size);
}

void plib_batch_begin(plib_batch_t *const batch, const void *const header, const int header_size,
                    const int capacity, const plib_batch_send_fn send, void *const user)
{
    batch->header_size = header_size<0 ? 0 : header_size>(int) sizeof(batch->header)
                             ? (int)sizeof(batch->header)
                             : header_size;
    if (batch->header_size > 0)
    {
        memcpy(batch->header, header, (size_t)batch->header_size);
    }
    batch->capacity =
        capacity > PLIB_PACKET_MAX_DATAGRAM || capacity <= 0 ? PLIB_PACKET_MAX_DATAGRAM : capacity;
    batch->send = send;
    batch->user = user;
    batch->datagrams = 0;
    start_datagram(batch);
}

void plib_batch_flush(plib_batch_t *const batch)
{
    if (batch->packet.size <= batch->header_size)
    {
        return; /* header only */
    }
    plib_write_u8(&batch->packet, PLIB_PACKET_END);
    if (!batch->packet.overflow && batch->send != NULL)
    {
        batch->send(batch->packet.data, batch->packet.size, batch->user);
    }
    batch->datagrams += 1;
    start_datagram(batch);
}

void plib_batch_add(plib_batch_t *const batch, const plib_writer_t *const chunk)
{
    if (chunk->overflow || chunk->size <= 0 || chunk->size > plib_batch_max_chunk(batch))
    {
        return;
    }
    if (batch->packet.size + chunk->size + 1 > batch->capacity)
    {
        plib_batch_flush(batch);
    }
    plib_write_bytes(&batch->packet, chunk->data, chunk->size);
}

int plib_batch_max_chunk(const plib_batch_t *const batch)
{
    return batch->capacity - batch->header_size - 1; /* room for the end byte */
}

/* ========================================================================== */
/* Reliable channel                                                           */
/* ========================================================================== */

void plib_reliable_outbox_init(plib_reliable_outbox_t *const outbox)
{
    memset(outbox, 0, sizeof(*outbox));
    outbox->next_id = 1u;
    outbox->acked_id = 0u;
}

bool plib_reliable_push(plib_reliable_outbox_t *const outbox, const unsigned int kind,
                      const void *const data, const int length)
{
    if (length < 0 || length > PLIB_RELIABLE_MAX_BYTES ||
        outbox->next_id - outbox->acked_id > PLIB_RELIABLE_CAPACITY - 1u)
    {
        return false;
    }
    plib_reliable_message_t *const message =
        &outbox->messages[outbox->next_id % PLIB_RELIABLE_CAPACITY];
    message->id = outbox->next_id;
    message->kind = (unsigned char)kind;
    message->length = length;
    if (length > 0)
    {
        memcpy(message->data, data, (size_t)length);
    }
    outbox->next_id += 1u;
    return true;
}

void plib_reliable_ack(plib_reliable_outbox_t *const outbox, const unsigned int acked_id)
{
    if (acked_id > outbox->acked_id && acked_id < outbox->next_id)
    {
        outbox->acked_id = acked_id;
    }
}

int plib_reliable_pending(const plib_reliable_outbox_t *const outbox,
                        const plib_reliable_message_t **const out, const int max_out)
{
    int count = 0;
    for (unsigned int id = outbox->acked_id + 1u; id < outbox->next_id && count < max_out; ++id)
    {
        const plib_reliable_message_t *const message = &outbox->messages[id % PLIB_RELIABLE_CAPACITY];
        if (message->id == id)
        {
            out[count] = message;
            ++count;
        }
    }
    return count;
}

void plib_reliable_inbox_init(plib_reliable_inbox_t *const inbox)
{
    inbox->done_id = 0u;
}

bool plib_reliable_accept(plib_reliable_inbox_t *const inbox, const unsigned int id)
{
    if (id != inbox->done_id + 1u)
    {
        return false;
    }
    inbox->done_id = id;
    return true;
}
