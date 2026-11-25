/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include "frame-valid.h"

int main(void)
{
    struct spa_chunk chunk={.size=4096};
    struct spa_data data={.type=SPA_DATA_DmaBuf,.chunk=&chunk};
    struct spa_meta_header header={0};
    struct spa_meta meta={.type=SPA_META_Header,.size=sizeof(header),.data=&header};
    struct spa_buffer buffer={.n_metas=1,.metas=&meta,.n_datas=1,.datas=&data};
    assert(frame_has_pixels(&buffer));
    chunk.size=0; /* Zero-size DMA-BUF payload is legal. */
    assert(frame_has_pixels(&buffer));
    chunk.flags=SPA_CHUNK_FLAG_CORRUPTED; /* Mutter's cursor-only update. */
    assert(!frame_has_pixels(&buffer));
    chunk.flags=0;header.flags=SPA_META_HEADER_FLAG_CORRUPTED;
    assert(!frame_has_pixels(&buffer));
    header.flags=0;assert(frame_has_pixels(&buffer));
    buffer.n_datas=0;assert(!frame_has_pixels(&buffer));
    assert(!frame_has_pixels(NULL));
    puts("PASS: valid images accepted; cursor-only/corrupted images rejected; DMA-BUF size-zero supported");
}
