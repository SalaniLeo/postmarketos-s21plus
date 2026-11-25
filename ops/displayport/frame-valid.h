/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdbool.h>
#include <spa/buffer/buffer.h>
#include <spa/buffer/meta.h>

static bool frame_has_pixels(const struct spa_buffer *buffer)
{
    if (!buffer || !buffer->n_datas || !buffer->datas[0].chunk)
        return false;
    if (buffer->datas[0].chunk->flags & SPA_CHUNK_FLAG_CORRUPTED)
        return false;
    const struct spa_meta_header *header = spa_buffer_find_meta_data(buffer, SPA_META_Header, sizeof(*header));
    if (header && (header->flags & SPA_META_HEADER_FLAG_CORRUPTED))
        return false;
    /* A valid DMA-BUF can have size zero; the corruption flags, rather than
     * byte size alone, distinguish Mutter's cursor-only/recycled buffers. */
    return true;
}
