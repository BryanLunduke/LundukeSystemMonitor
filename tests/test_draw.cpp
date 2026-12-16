// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "draw.hpp"

#include <cairomm/surface.h>

#include <cmath>
#include <iostream>
#include <vector>

namespace {

int failures = 0;

void check(bool cond, const char* file, int line, const char* text) {
  if (cond) return;
  std::cerr << file << ":" << line << "  " << text << "\n";
  ++failures;
}

#define CHECK(cond) check(static_cast<bool>(cond), __FILE__, __LINE__, #cond)

struct Pix {
  int r = 0;
  int g = 0;
  int b = 0;
};

Pix pix(const Cairo::RefPtr<Cairo::ImageSurface>& surface, int x, int y) {
  const unsigned char* row = surface->get_data() + static_cast<std::size_t>(y) * surface->get_stride();
  const unsigned char* p = row + static_cast<std::size_t>(x) * 4;
  // Cairo ARGB32 is native-endian. On little endian the bytes are B, G, R, A.
  return {p[2], p[1], p[0]};
}

bool strong(Pix p) { return p.r > 80 || p.g > 80 || p.b > 80; }

// True when this column of the plot is not just the empty background.
bool column_has_ink(const Cairo::RefPtr<Cairo::ImageSurface>& surface, lsm::Rect rect, int x) {
  const int y0 = static_cast<int>(std::ceil(rect.y));
  const int y1 = static_cast<int>(std::floor(rect.y + rect.h));
  for (int y = y0; y < y1; ++y) {
    if (strong(pix(surface, x, y))) return true;
  }
  return false;
}

struct Coverage {
  int left = 0;
  int right = 0;
  int total = 0;
  int columns = 0;
};

Coverage cover(const Cairo::RefPtr<Cairo::ImageSurface>& surface, lsm::Rect rect) {
  Coverage out;
  const int x0 = static_cast<int>(std::ceil(rect.x)) + 2;
  const int x1 = static_cast<int>(std::floor(rect.x + rect.w)) - 2;
  const int left_end = static_cast<int>(rect.x + rect.w * 0.12);
  const int right_begin = static_cast<int>(rect.x + rect.w * 0.88);
  for (int x = x0; x < x1; ++x) {
    ++out.columns;
    if (!column_has_ink(surface, rect, x)) continue;
    ++out.total;
    if (x < left_end) ++out.left;
    if (x > right_begin) ++out.right;
  }
  return out;
}

void expect_full_width(const Coverage& got, const char* what) {
  if (got.left < 4 || got.right < 4 || got.total < got.columns * 7 / 10) {
    std::cerr << what << " left=" << got.left << " right=" << got.right << " total=" << got.total
              << " columns=" << got.columns << "\n";
  }
  CHECK(got.left >= 4);
  CHECK(got.right >= 4);
  CHECK(got.total >= got.columns * 7 / 10);
}

Cairo::RefPtr<Cairo::ImageSurface> blank(int w, int h) {
  auto surface = Cairo::ImageSurface::create(Cairo::FORMAT_ARGB32, w, h);
  auto cr = Cairo::Context::create(surface);
  lsm::paint_bg(cr, w, h);
  surface->flush();
  return surface;
}

}  // namespace

int main() {
  const lsm::Rect plot{16, 16, 368, 128};

  {
    // A handful of samples must cross the whole plot. Parking them on a
    // 90-slot clock leaves only a mark at the right edge, which is the
    // 0.3.0 regression.
    auto surface = blank(400, 160);
    auto cr = Cairo::Context::create(surface);
    const std::vector<double> samples{0.15, 0.35, 0.55, 0.40, 0.70, 0.50, 0.80};
    lsm::stroke_series(cr, plot, samples, 0, 1, lsm::theme::green, 1.6, false, true);
    surface->flush();
    expect_full_width(cover(surface, plot), "short cpu history");

    // The fill under a high memory line is the band below the stroke, on
    // the left as well as the right.
    bool fill_left = false;
    bool fill_right = false;
    // Just above the 0% baseline, which the fill always reaches.
    const int y = static_cast<int>(plot.y + plot.h - 10);
    const int xl = static_cast<int>(plot.x + plot.w * 0.08);
    const int xr = static_cast<int>(plot.x + plot.w * 0.92);
    for (int dy = -2; dy <= 2 && !fill_left; ++dy) {
      const Pix p = pix(surface, xl, y + dy);
      if (p.g > 20 && p.g < 180) fill_left = true;
    }
    for (int dy = -2; dy <= 2 && !fill_right; ++dy) {
      const Pix p = pix(surface, xr, y + dy);
      if (p.g > 20 && p.g < 180) fill_right = true;
    }
    CHECK(fill_left);
    CHECK(fill_right);
  }

  {
    auto surface = blank(400, 160);
    auto cr = Cairo::Context::create(surface);
    std::vector<double> mem(40, 0.72);
    lsm::stroke_series(cr, plot, mem, 0, 1, lsm::theme::magenta, 1.6, false, true);
    surface->flush();
    expect_full_width(cover(surface, plot), "memory history");
  }

  {
    // About 1 KB/s must stay near the centre line, across the full width,
    // rather than a diagonal pinned to the top and bottom edges.
    auto surface = blank(400, 160);
    auto cr = Cairo::Context::create(surface);
    const std::vector<double> rate(12, 1024.0);
    lsm::stroke_mirror(cr, plot, rate, rate, lsm::theme::cyan, lsm::theme::magenta);
    surface->flush();
    expect_full_width(cover(surface, plot), "network history");

    int min_y = 10000;
    int max_y = -1;
    const int y0 = static_cast<int>(std::ceil(plot.y));
    const int y1 = static_cast<int>(std::floor(plot.y + plot.h));
    const int x0 = static_cast<int>(std::ceil(plot.x));
    const int x1 = static_cast<int>(std::floor(plot.x + plot.w));
    for (int y = y0; y < y1; ++y) {
      for (int x = x0; x < x1; ++x) {
        if (!strong(pix(surface, x, y))) continue;
        if (y < min_y) min_y = y;
        if (y > max_y) max_y = y;
      }
    }
    const double top = plot.y + plot.h * 0.25;
    const double bot = plot.y + plot.h * 0.75;
    if (!(min_y > top && max_y < bot)) {
      std::cerr << "network y span " << min_y << ".." << max_y << " plot " << plot.y << ".."
                << (plot.y + plot.h) << "\n";
    }
    CHECK(min_y > top);
    CHECK(max_y < bot);
  }

  if (failures) {
    std::cerr << failures << " draw checks failed\n";
    return 1;
  }
  std::cout << "draw tests ok\n";
  return 0;
}
