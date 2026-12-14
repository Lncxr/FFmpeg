/*
 * Sony PlayStation ADPCM parser
 * Copyright (c) 2026 Laniel Riddick
 *
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

/**
 * @file
 * Sony PlayStation ADS block parser.
 * Reassembles interleaved PCM, PSX ADPCM, and IMA ADPCM blocks split across packets.
 */

#include "parser.h"
#include "parser_internal.h"

static int psx_parse(AVCodecParserContext *s, AVCodecContext *avctx,
                     const uint8_t **out, int *out_size, const uint8_t *buf,
                     int buf_size) {
  ParseContext *pc = s->priv_data;
  int block = avctx->block_align;
  int channels = avctx->ch_layout.nb_channels;
  int pcm = avctx->codec_id == AV_CODEC_ID_PCM_S16LE_PLANAR;
  int ima = avctx->codec_id == AV_CODEC_ID_ADPCM_IMA_RSSD;
  int frame_size = pcm ? 2 : ima ? 1 : 16;
  int frame_samples = pcm ? 1 : ima ? 2 : 28;
  int block_samples, next;

  if (s->flags & PARSER_FLAG_COMPLETE_FRAMES) {
    if (channels > 0 && channels <= 8)
      s->duration = FFMIN(
          (int64_t)buf_size / (frame_size * channels) * frame_samples, INT_MAX);
    *out = buf;
    *out_size = buf_size;
    return buf_size;
  }

  if (channels <= 0 || channels > 8 || block < 0 ||
      block > INT_MAX - AV_INPUT_BUFFER_PADDING_SIZE ||
      (block && block % (frame_size * channels))) {
    av_log(avctx, AV_LOG_ERROR, "Invalid PlayStation audio block alignment\n");
    *out = buf;
    *out_size = buf_size;
    return buf_size;
  }
  if (!block)
    block = frame_size * channels;
  if ((int64_t)block / (frame_size * channels) * frame_samples > INT_MAX) {
    av_log(avctx, AV_LOG_ERROR, "PlayStation audio block is too large\n");
    *out = buf;
    *out_size = buf_size;
    return buf_size;
  }
  block_samples = block / (frame_size * channels) * frame_samples;

  if (pc->index)
    next = block - pc->index;
  else if (pcm || ima)
    next = block;
  else
    next = FFMIN(buf_size / block, INT_MAX / block_samples) * block;
  if (!next || next > buf_size)
    next = END_NOT_FOUND;

  if (ff_combine_frame(pc, next, &buf, &buf_size) < 0 || !buf_size) {
    *out = NULL;
    *out_size = 0;
    return buf_size;
  }
  /* TODO: Find an example of this - possibly a non-issue */
  // if (buf_size % block) {
  //   av_log(avctx, AV_LOG_WARNING, "Discarding incomplete PlayStation audio block\n");
  //   buf_size -= buf_size % block;
  if (buf_size % block) {
    av_log(avctx, AV_LOG_ERROR, "Incomplete PlayStation audio block\n");
    if (pcm || ima) {
      *out = NULL;
      *out_size = 0;
      return next;
    }
  }
  s->duration = buf_size / (frame_size * channels) * frame_samples;
  *out = buf;
  *out_size = buf_size;
  return next;
}

const FFCodecParser ff_adpcm_psx_parser = {
    PARSER_CODEC_LIST(AV_CODEC_ID_ADPCM_PSX, AV_CODEC_ID_PCM_S16LE_PLANAR,
                      AV_CODEC_ID_ADPCM_IMA_RSSD),
    .priv_data_size = sizeof(ParseContext),
    .parse = psx_parse,
    .close = ff_parse_close,
};
