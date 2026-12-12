#include "minideen_common.h"

#if MINIDEEN_NEON
#include <algorithm>

// (sum * 2 + counter) / (counter * 2) like the C routine: float estimate, then corrected with exact products.
static inline uint32x4_t div_round(uint32x4_t sum, uint32x4_t counter) {
  const float32x4_t one = vdupq_n_f32(1.0f);
  float32x4_t s = vcvtq_f32_u32(sum);
  float32x4_t c = vcvtq_f32_u32(counter);
  float32x4_t r = vcvtq_f32_u32(vcvtq_u32_f32(vaddq_f32(vdivq_f32(s, c), vdupq_n_f32(0.5f))));
  float32x4_t half = vmulq_n_f32(c, 0.5f);
  float32x4_t t = vsubq_f32(vmulq_f32(r, c), s);
  r = vbslq_f32(vcgtq_f32(t, half), vsubq_f32(r, one), r);
  r = vbslq_f32(vcleq_f32(t, vnegq_f32(half)), vaddq_f32(r, one), r);
  return vcvtq_u32_f32(r);
}

template <PathType pt>
static void core_8(const uint8_t *srcp, uint8_t *dstp, int y, int height, int stride, uint8x16_t th, int diff_l, int diff_r, int radius) {
  alignas(64) uint8_t border_check[64] = {};

  if constexpr (pt == Slow) {
    for (int i = 0; i < 64; i++)
      if (i - radius >= -diff_l && i - radius < diff_r)
        border_check[i] = 0xFF;
  }

  uint8x16_t center_pixel = vld1q_u8(srcp);

  uint16x8_t sum_lo = vshll_n_u8(vget_low_u8(center_pixel), 1);
  uint16x8_t sum_hi = vshll_n_u8(vget_high_u8(center_pixel), 1);

  uint8x16_t counter = vdupq_n_u8(2);

  int yyT = std::max(-y, -radius);
  int yyB = std::min(radius, height - y - 1);

  for (int yy = yyT; yy <= yyB; yy++) {
    for (int xx = -radius; xx <= radius; xx++) {
      uint8x16_t neighbour_pixel = vld1q_u8(srcp + yy * stride + xx);

      uint8x16_t mask = vcltq_u8(vabdq_u8(center_pixel, neighbour_pixel), th);

      if constexpr (pt == Slow)
        mask = vandq_u8(mask, vld1q_u8(border_check + radius + xx));

      // Subtract 255 aka -1
      counter = vsubq_u8(counter, mask);

      uint8x16_t pixels = vandq_u8(mask, neighbour_pixel);

      sum_lo = vaddw_u8(sum_lo, vget_low_u8(pixels));
      sum_hi = vaddw_u8(sum_hi, vget_high_u8(pixels));
    }
  }

  uint16x8_t counter_lo = vmovl_u8(vget_low_u8(counter));
  uint16x8_t counter_hi = vmovl_u8(vget_high_u8(counter));

  uint32x4_t result_1 = div_round(vmovl_u16(vget_low_u16(sum_lo)), vmovl_u16(vget_low_u16(counter_lo)));
  uint32x4_t result_2 = div_round(vmovl_u16(vget_high_u16(sum_lo)), vmovl_u16(vget_high_u16(counter_lo)));
  uint32x4_t result_3 = div_round(vmovl_u16(vget_low_u16(sum_hi)), vmovl_u16(vget_low_u16(counter_hi)));
  uint32x4_t result_4 = div_round(vmovl_u16(vget_high_u16(sum_hi)), vmovl_u16(vget_high_u16(counter_hi)));

  uint16x8_t result_lo = vcombine_u16(vmovn_u32(result_1), vmovn_u32(result_2));
  uint16x8_t result_hi = vcombine_u16(vmovn_u32(result_3), vmovn_u32(result_4));

  vst1q_u8(dstp, vcombine_u8(vmovn_u16(result_lo), vmovn_u16(result_hi)));
}

template <PathType pt>
static void core_16(const uint16_t *srcp, uint16_t *dstp, int y, int height, int stride, uint16x8_t th, int diff_l, int diff_r, int radius) {
  alignas(64) uint16_t border_check[64] = {};

  if constexpr (pt == Slow) {
    for (int i = 0; i < 64; i++)
      if (i - radius >= -diff_l && i - radius < diff_r)
        border_check[i] = 0xFFFF;
  }

  uint16x8_t center_pixel = vld1q_u16(srcp);

  uint32x4_t sum_lo = vshll_n_u16(vget_low_u16(center_pixel), 1);
  uint32x4_t sum_hi = vshll_n_u16(vget_high_u16(center_pixel), 1);

  uint16x8_t counter = vdupq_n_u16(2);

  int yyT = std::max(-y, -radius);
  int yyB = std::min(radius, height - y - 1);

  for (int yy = yyT; yy <= yyB; yy++) {
    for (int xx = -radius; xx <= radius; xx++) {
      uint16x8_t neighbour_pixel = vld1q_u16(srcp + yy * stride + xx);

      uint16x8_t mask = vcltq_u16(vabdq_u16(center_pixel, neighbour_pixel), th);

      if constexpr (pt == Slow)
        mask = vandq_u16(mask, vld1q_u16(border_check + radius + xx));

      // Subtract 65535 aka -1
      counter = vsubq_u16(counter, mask);

      uint16x8_t pixels = vandq_u16(mask, neighbour_pixel);

      sum_lo = vaddw_u16(sum_lo, vget_low_u16(pixels));
      sum_hi = vaddw_u16(sum_hi, vget_high_u16(pixels));
    }
  }

  uint32x4_t result_lo = div_round(sum_lo, vmovl_u16(vget_low_u16(counter)));
  uint32x4_t result_hi = div_round(sum_hi, vmovl_u16(vget_high_u16(counter)));

  vst1q_u16(dstp, vcombine_u16(vmovn_u32(result_lo), vmovn_u32(result_hi)));
}

void minideen_NEON_8(const uint8_t *srcp, uint8_t *dstp, int width, int height, int src_stride, int dst_stride, unsigned threshold, int radius)
{
  const uint8x16_t th = vdupq_n_u8(static_cast<uint8_t>(threshold));

  const int step = 16;

  int fast_path_l = (radius | (step - 1)) + 1;
  // Planes narrower than radius would start the right border loop before the row.
  int fast_path_r = std::max((width - radius) & -step, 0);

  for (int y = 0; y < height; y++) {
    for (int x = 0; x < fast_path_l; x += step)
      core_8<Slow>(srcp+x, dstp+x, y, height, src_stride, th, x, width - x, radius);
    for (int x = fast_path_l; x < fast_path_r; x += step)
      core_8<Fast>(srcp+x, dstp+x, y, height, src_stride, th, 0, 0, radius);
    for (int x = fast_path_r; x < width; x += step)
      core_8<Slow>(srcp+x, dstp+x, y, height, src_stride, th, x, width - x, radius);

    srcp += src_stride;
    dstp += dst_stride;
  }
}

void minideen_NEON_16(const uint8_t *srcp8, uint8_t *dstp8, int width, int height, int src_stride, int dst_stride, unsigned threshold, int radius)
{
  const uint16_t *srcp = reinterpret_cast<const uint16_t *>(srcp8);
  uint16_t *dstp = reinterpret_cast<uint16_t *>(dstp8);
  src_stride /= 2;
  dst_stride /= 2;

  const uint16x8_t th = vdupq_n_u16(static_cast<uint16_t>(threshold));

  const int step = 8;

  int fast_path_l = (radius | (step - 1)) + 1;
  // Planes narrower than radius would start the right border loop before the row.
  int fast_path_r = std::max((width - radius) & -step, 0);

  for (int y = 0; y < height; y++) {
    for (int x = 0; x < fast_path_l; x += step)
      core_16<Slow>(srcp+x, dstp+x, y, height, src_stride, th, x, width - x, radius);
    for (int x = fast_path_l; x < fast_path_r; x += step)
      core_16<Fast>(srcp+x, dstp+x, y, height, src_stride, th, 0, 0, radius);
    for (int x = fast_path_r; x < width; x += step)
      core_16<Slow>(srcp+x, dstp+x, y, height, src_stride, th, x, width - x, radius);

    srcp += src_stride;
    dstp += dst_stride;
  }
}

#endif
