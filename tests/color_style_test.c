#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../src/parse.c"

static void assert_close(float actual, float expected) {
  assert(fabsf(actual - expected) < 0.0001f);
}

int main(void) {
  struct settings settings = {};
  char glow_gradient[] =
      "active_color=glow(gradient(top_left=0xffff0000,bottom_right=0xff0000ff))";
  char* glow_gradient_arguments[] = { glow_gradient };

  uint32_t mask = parse_settings(&settings, 1, glow_gradient_arguments);
  assert(mask == BORDER_UPDATE_MASK_ACTIVE);
  assert(settings.active_window.stype == COLOR_STYLE_GRADIENT);
  assert(settings.active_window.glow);
  assert(settings.active_window.gradient.direction == TL_TO_BR);
  assert(settings.active_window.gradient.color1 == 0xffff0000);
  assert(settings.active_window.gradient.color2 == 0xff0000ff);

  char reverse_glow_gradient[] =
      "active_color=glow(gradient(top_right=0xff00ff00,bottom_left=0xffffffff))";
  char* reverse_glow_gradient_arguments[] = { reverse_glow_gradient };
  mask = parse_settings(&settings, 1, reverse_glow_gradient_arguments);
  assert(mask == BORDER_UPDATE_MASK_ACTIVE);
  assert(settings.active_window.glow);
  assert(settings.active_window.gradient.direction == TR_TO_BL);

  char plain_gradient[] =
      "active_color=gradient(top_left=0xff010203,bottom_right=0xff040506)";
  char* plain_gradient_arguments[] = { plain_gradient };
  mask = parse_settings(&settings, 1, plain_gradient_arguments);
  assert(mask == BORDER_UPDATE_MASK_ACTIVE);
  assert(settings.active_window.stype == COLOR_STYLE_GRADIENT);
  assert(!settings.active_window.glow);
  assert(settings.active_window.gradient.direction == TL_TO_BR);

  char solid_glow[] = "active_color=glow(0xff123456)";
  char* solid_glow_arguments[] = { solid_glow };
  mask = parse_settings(&settings, 1, solid_glow_arguments);
  assert(mask == BORDER_UPDATE_MASK_ACTIVE);
  assert(settings.active_window.stype == COLOR_STYLE_SOLID);
  assert(settings.active_window.glow);
  assert(settings.active_window.color == 0xff123456);

  char plain_solid[] = "active_color=0xffabcdef";
  char* plain_solid_arguments[] = { plain_solid };
  mask = parse_settings(&settings, 1, plain_solid_arguments);
  assert(mask == BORDER_UPDATE_MASK_ACTIVE);
  assert(settings.active_window.stype == COLOR_STYLE_SOLID);
  assert(!settings.active_window.glow);
  assert(settings.active_window.color == 0xffabcdef);

  struct color_style previous_style = settings.active_window;
  char invalid[] = "active_color=glow(0xff123456)trailing";
  char* invalid_arguments[] = { invalid };
  mask = parse_settings(&settings, 1, invalid_arguments);
  assert(mask == 0);
  assert(memcmp(&settings.active_window,
                &previous_style,
                sizeof(struct color_style)) == 0);

  float a, r, g, b;
  colors_mix(0xffff0000, 0xff0000ff, &a, &r, &g, &b);
  assert_close(a, 1.0f);
  assert_close(r, 0.5f);
  assert_close(g, 0.0f);
  assert_close(b, 0.5f);

  colors_mix(0x00ff0000, 0xff0000ff, &a, &r, &g, &b);
  assert_close(a, 0.5f);
  assert_close(r, 0.0f);
  assert_close(g, 0.0f);
  assert_close(b, 1.0f);

  assert(colors_lerp(0xffff0000, 0xff0000ff, 0.0f) == 0xffff0000);
  assert(colors_lerp(0xffff0000, 0xff0000ff, 1.0f) == 0xff0000ff);
  assert(colors_lerp(0xffff0000, 0xff0000ff, 0.5f) == 0xff800080);

  // Fading from transparent keeps the target rgb instead of passing through
  // the invisible black of 0x00000000
  assert(colors_lerp(0x00000000, 0xffffffff, 0.5f) == 0x80ffffff);
  assert(colors_lerp(0xffffffff, 0x00000000, 0.5f) == 0x80ffffff);
  assert(colors_lerp(0x00000000, 0x00ffffff, 0.5f) == 0);

  char fade[] = "fade_duration=200";
  char* fade_arguments[] = { fade };
  mask = parse_settings(&settings, 1, fade_arguments);
  assert(mask == BORDER_UPDATE_MASK_SETTING);
  assert_close(settings.fade_duration, 200.0f);

  char fade_zero[] = "fade_duration=0";
  char* fade_zero_arguments[] = { fade_zero };
  mask = parse_settings(&settings, 1, fade_zero_arguments);
  assert(mask == BORDER_UPDATE_MASK_SETTING);
  assert_close(settings.fade_duration, 0.0f);

  settings.fade_duration = 150.0f;
  char fade_negative[] = "fade_duration=-5";
  char fade_inf[] = "fade_duration=inf";
  char fade_nan[] = "fade_duration=nan";
  char* fade_invalid_arguments[] = { fade_negative, fade_inf, fade_nan };
  mask = parse_settings(&settings, 3, fade_invalid_arguments);
  assert(mask == 0);
  assert_close(settings.fade_duration, 150.0f);

  puts("color style parsing, glow mixing and fade: ok");
  return 0;
}
