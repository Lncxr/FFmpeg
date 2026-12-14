/*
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
 * Tests reconstruction and deocding of packetised IMA ADPCM.
 * Assumes 64 bytes per channel, two samples (nibbles) per byte.
 */

#include <stdio.h>
#include <string.h>

#include "libavcodec/avcodec.h"
#include "libavutil/channel_layout.h"

int main(void) {
  /*
   * Regression test against IMA ADPCM rounding errors per:
   * https://wiki.multimedia.cx/index.php/IMA_ADPCM#Optimization
   * 
   * For example, using a nibble value of 0x3 with a step size of 7:
   *
   * `ff_adpcm_ima_qt_expand_nibble` (shift-and-add):
   *    ((7 >> 3) + (7 >> 1) + (7 >> 2)) = 4
   * Aligns with expected[0]
   * 
   * `adpcm_ima_expand_nibble` (straight multiplication-division):
   *    ((2 * 3 + 1) * 7 / 8) = 6
   * Misaligns with expected[0]
   */
  static const struct {
    int sample;
    int lhs;
    int rhs;
  } expected[] = {
      {0, 4, -4},          {1, 8, -8},          {2, 19, -19},
      {3, 49, -49},        {6, 541, -541},      {9, 5439, -5439},
      {11, 25047, -25047}, {12, 32767, -32768}, {18, -28669, 28668},
      {19, -32768, 32767}, {33, -32768, 32767}, {34, -28673, 32767},
      {35, -24949, 32767}, {63, 9696, 32767},   {127, 12241, 32767},
  };
  const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_ADPCM_IMA_RSSD);
  AVCodecParserContext *parser = av_parser_init(AV_CODEC_ID_ADPCM_IMA_RSSD);
  AVCodecContext *ctx = avcodec_alloc_context3(codec);
  AVPacket *pkt = av_packet_alloc();
  AVFrame *frame = av_frame_alloc();
  uint8_t input[128 + AV_INPUT_BUFFER_PADDING_SIZE] = {0};
  uint8_t data[256];
  const int sizes[] = {31, 97, 128};
  int pos = 0, blocks = 0, result = 1;

  if (!codec || !parser || !ctx || !pkt || !frame)
    goto end;
  ctx->sample_rate = 48000;
  ctx->block_align = 128;
  av_channel_layout_default(&ctx->ch_layout, 2);
  if (avcodec_open2(ctx, codec, NULL) < 0)
    goto end;

  for (int i = 0; i < 2; i++) {
    memset(data + i * 128, 0x12, 64);
    memset(data + i * 128 + 64, 0x98, 64);
  }

  for (int i = 0; i < 3; i++) {
    uint8_t *out;
    int out_size, consumed;

    memset(input, 0, sizeof(input));
    memcpy(input, data + pos, sizes[i]);
    consumed = av_parser_parse2(parser, ctx, &out, &out_size, input, sizes[i],
                                AV_NOPTS_VALUE, AV_NOPTS_VALUE, pos);
    if (consumed != sizes[i] || out_size != (i ? 128 : 0))
      goto end;
    pos += consumed;
    if (!out_size)
      continue;
    if (parser->duration != 128 || av_new_packet(pkt, out_size) < 0)
      goto end;
    memcpy(pkt->data, out, out_size);
    if (avcodec_send_packet(ctx, pkt) < 0 ||
        avcodec_receive_frame(ctx, frame) < 0)
      goto end;
    av_packet_unref(pkt);
    if (frame->format != AV_SAMPLE_FMT_S16P || frame->nb_samples != 128)
      goto end;
    for (int n = 0; n < 128; n++) {
      int sample = blocks * 128 + n + 1;
      if (((int16_t *)frame->extended_data[0])[n] !=
              (sample / 2) * 4 + (sample % 2) ||
          ((int16_t *)frame->extended_data[1])[n] != -(sample + 1) / 2)
        goto end;
    }
    av_frame_unref(frame);
    blocks++;
  }
  if (blocks != 2)
    goto end;

  avcodec_flush_buffers(ctx);
  if (av_new_packet(pkt, 128) < 0)
    goto end;
  memset(pkt->data, 0, 128);
  pkt->data[0] = 0x33;
  memset(pkt->data + 1, 0x77, 8);
  memset(pkt->data + 9, 0xff, 8);
  pkt->data[64] = 0xbb;
  memset(pkt->data + 65, 0xff, 8);
  memset(pkt->data + 73, 0x77, 8);
  if (avcodec_send_packet(ctx, pkt) < 0 ||
      avcodec_receive_frame(ctx, frame) < 0)
    goto end;
  av_packet_unref(pkt);
  if (frame->format != AV_SAMPLE_FMT_S16P || frame->nb_samples != 128)
    goto end;
  for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
    int n = expected[i].sample;
    int lhs = ((int16_t *)frame->extended_data[0])[n];
    int rhs = ((int16_t *)frame->extended_data[1])[n];

    // TODO:
    if (lhs != expected[i].lhs || rhs != expected[i].rhs) {
      av_log(NULL, AV_LOG_ERROR,
             "Failed - sample %d: got %d, %d; expected %d, %d\n", n, lhs, rhs,
             expected[i].lhs, expected[i].rhs);
      goto end;
    }
  }
  result = 0;

end:
  av_frame_free(&frame);
  av_packet_free(&pkt);
  avcodec_free_context(&ctx);
  av_parser_close(parser);
  return result;
}
