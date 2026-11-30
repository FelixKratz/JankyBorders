#include "border.h"
#include "hashtable.h"
#include "misc/extern.h"
#include "windows.h"
#include <pthread.h>
#include <time.h>

extern struct settings g_settings;

struct settings* border_get_settings(struct border* border) {
  assert(pthread_main_np() != 0);
  return border->setting_override.enabled
         ? &border->setting_override
         : &g_settings;
}

static void border_destroy_window(struct border* border) {
  for (int i = 0; i < border->num_pieces; i++) {
    if (border->wids[i]) SLSReleaseWindow(border->cid, border->wids[i]);
    border->wids[i] = 0;
  }
  border->num_pieces = 0;
}

// Splits the (origin zero) border frame into the pieces that actually need
// pixels. Everything drawn lies outside the target window's rounded outline,
// so only a ring of thickness `offset + corner radius` has to be backed.
static int border_layout_pieces(struct border* border, CGRect frame, struct settings* settings, CGRect pieces[BORDER_MAX_PIECES]) {
  float offset = settings->border_width + BORDER_PADDING;
  float inward = fmaxf(fmaxf(border->radius, border->inner_radius),
                       fmaxf(9.f, BORDER_TSMN                    )) + 2.f;
  float t = ceilf(offset + inward);
  float w = frame.size.width;
  float h = frame.size.height;

  // Fractional frame sizes (e.g. width=13.3) would put the pieces on a
  // different pixel grid than the full window: keep a single window there.
  if (border->is_proxy
      || settings->show_background
      || w != floorf(w)
      || h != floorf(h)
      || w <= 2.f * t
      || h <= 2.f * t + 1.f) {
    pieces[0] = frame;
    return 1;
  }

  // Piece origins are kept on whole points, such that every piece samples
  // the exact same pixel grid as a single full-size window would.
  float right = floorf(w - t);
  float bottom = floorf(h - t);
  pieces[0] = CGRectMake(0, 0, w, t);                         // top
  pieces[1] = CGRectMake(0, bottom, w, h - bottom);           // bottom
  pieces[2] = CGRectMake(0, t, t, bottom - t);                // left
  pieces[3] = CGRectMake(right, t, w - right, bottom - t);    // right
  return 4;
}

static bool border_check_too_small(struct border* border, CGRect window_frame) {
  CGRect smallest_rect = CGRectInset(window_frame, 1.0, 1.0);
  if (smallest_rect.size.width < 2.f * border->inner_radius
      || smallest_rect.size.height < 2.f * border->inner_radius) {
    return true;
  }
  return false;
}

static bool border_calculate_bounds(struct border* border, CGRect* frame, struct settings* settings) {
  CGRect window_frame;
  if (border->is_proxy) window_frame = border->target_bounds;
  else SLSGetWindowBounds(border->cid, border->target_wid, &window_frame);

  border->target_bounds = window_frame;
  border->too_small = border_check_too_small(border, window_frame);
  if (border->too_small) {
    border_hide(border);
    return false;
  }

  float border_offset = - settings->border_width - BORDER_PADDING;
  *frame = CGRectInset(window_frame, border_offset, border_offset);

  border->origin = frame->origin;
  frame->origin = CGPointZero;


  window_frame.origin = (CGPoint){ -border_offset, -border_offset };
  border->drawing_bounds = window_frame;

  return true;
}

static void border_draw_content(struct border* border, CGContextRef context, CGRect frame, struct settings* settings) {
  CGContextSaveGState(context);
  struct color_style color_style = border->focused
                                   ? settings->active_window
                                   : settings->inactive_window;

  CGGradientRef gradient = NULL;
  CGPoint gradient_dir[2];
  if (color_style.stype == COLOR_STYLE_SOLID
     || color_style.stype == COLOR_STYLE_GLOW) {
    bool glow = color_style.stype == COLOR_STYLE_GLOW;
    drawing_set_stroke_and_fill(context, color_style.color, glow);
  } else if (color_style.stype == COLOR_STYLE_GRADIENT) {
    CGAffineTransform trans = CGAffineTransformMakeScale(frame.size.width,
                                                         frame.size.height);
    gradient = drawing_create_gradient(&color_style.gradient,
                                       trans,
                                       gradient_dir          );
  }

  CGContextSetLineWidth(context, settings->border_width);
  CGContextClearRect(context, frame);

  CGRect path_rect = border->drawing_bounds;
  CGMutablePathRef inner_clip_path = CGPathCreateMutable();
  if (settings->border_style == BORDER_STYLE_SQUARE
      && settings->border_order == BORDER_ORDER_ABOVE
      && settings->border_width >= BORDER_TSMW) {
    // Inset the frame to overlap the rounding of macOS windows to create a
    // truly square border
    path_rect = CGRectInset(border->drawing_bounds,
                            BORDER_TSMN,
                            BORDER_TSMN            );

    CGPathAddRect(inner_clip_path, NULL, path_rect);
  } else {
    CGPathAddRoundedRect(inner_clip_path,
                         NULL,
                         CGRectInset(path_rect, 1.0, 1.0),
                         border->inner_radius,
                         border->inner_radius             );
  }
  drawing_clip_between_rect_and_path(context, frame, inner_clip_path);

  if (settings->border_style == BORDER_STYLE_SQUARE) {
    if (color_style.stype == COLOR_STYLE_SOLID
       || color_style.stype == COLOR_STYLE_GLOW) {
      drawing_draw_square_with_inset(context,
                                     path_rect,
                                     -settings->border_width / 2.f);
    }
    else if (color_style.stype == COLOR_STYLE_GRADIENT) {
      drawing_draw_square_gradient_with_inset(context,
                                              gradient,
                                              gradient_dir,
                                              path_rect,
                                              -settings->border_width / 2.f);
    }
  } else {
    float corner_radius = settings->border_style == BORDER_STYLE_ROUND_UNIFORM ? 9.0 : border->radius;

    if (settings->border_style == BORDER_STYLE_ROUND_UNIFORM) {
      drawing_draw_rounded_rect_with_inset(context,
                                           path_rect,
                                           corner_radius,
                                           true            );
    }

    if (color_style.stype == COLOR_STYLE_SOLID
       || color_style.stype == COLOR_STYLE_GLOW) {
      drawing_draw_rounded_rect_with_inset(context,
                                           path_rect,
                                           corner_radius,
                                           false           );
    } else if (color_style.stype == COLOR_STYLE_GRADIENT) {
      drawing_draw_rounded_gradient_with_inset(context,
                                               gradient,
                                               gradient_dir,
                                               path_rect,
                                               corner_radius  );
    }
  }
  CGGradientRelease(gradient);

  if (settings->show_background && settings->border_order != 1) {
    CGContextRestoreGState(context);
    CGContextSaveGState(context);
    color_style = settings->background;
    if (color_style.stype == COLOR_STYLE_SOLID
       || color_style.stype == COLOR_STYLE_GLOW) {
      drawing_draw_filled_path(context,
                               inner_clip_path,
                               color_style.color);
    }
  }
  CFRelease(inner_clip_path);
  CGContextFlush(context);
  CGContextRestoreGState(context);
}

// Draws the part of the full border frame that is covered by `piece` into a
// context whose origin is the bottom left corner of that piece.
static void border_draw_piece(struct border* border, CGContextRef context, CGRect frame, CGRect piece, struct settings* settings) {
  // Pieces are top-left based, the context is bottom-left based: shift the
  // full border drawing such that this context shows its slice of it.
  CGContextTranslateCTM(context,
                        -piece.origin.x,
                        -(frame.size.height
                          - piece.origin.y
                          - piece.size.height));
  border_draw_content(border, context, frame, settings);
}

static void border_draw(struct border* border, CGRect frame, struct settings* settings) {
  border->needs_redraw = false;
  for (int i = 0; i < border->num_pieces; i++) {
    uint32_t wid = border->wids[i];
    // The drawing context is only kept alive while drawing: holding it keeps
    // a client-side copy of the backing store resident for every window.
    CGContextRef context = SLWindowContextCreate(border->cid, wid, NULL);
    if (context) {
      CGContextSetInterpolationQuality(context, kCGInterpolationNone);
      border_draw_piece(border, context, frame, border->pieces[i], settings);
      CGContextRelease(context);
      SLSFlushWindowContentRegion(border->cid, wid, NULL);
    }
    SLSWindowThaw(border->cid, wid);
  }
}

static void border_create_windows(struct border* border, CGRect frame, CGRect* pieces, int count, bool unmanaged, bool hidpi) {
  pthread_mutex_lock(&border->mutex);
  int cid = border->cid;
  if (!border->sid) border->sid = window_space_id(cid, border->target_wid);

  for (int i = 0; i < count; i++) {
    CGRect shape = { CGPointZero, pieces[i].size };
    if (CGRectIsNull(pieces[i])) shape = pieces[i];
    border->wids[i] = window_create(cid, shape, hidpi, unmanaged);
    border->pieces[i] = pieces[i];
    window_send_to_space(cid, border->wids[i], border->sid);
  }
  border->num_pieces = count;

  border->frame = frame;
  border->needs_redraw = true;
  pthread_mutex_unlock(&border->mutex);
}

void border_create_window(struct border* border, CGRect frame, bool unmanaged, bool hidpi) {
  border_create_windows(border, frame, &frame, 1, unmanaged, hidpi);
}

static CGPoint border_piece_origin(struct border* border, int i) {
  return (CGPoint){ border->origin.x + border->pieces[i].origin.x,
                    border->origin.y + border->pieces[i].origin.y };
}

void border_update_internal(struct border* border, struct settings* settings) {
  if (border->external_proxy_wid) return;

  int cid = border->cid;
  CGRect frame;
  if (!border_calculate_bounds(border, &frame, settings)) return;

  uint64_t tags = window_tags(cid, border->target_wid);
  border->sticky = tags & WINDOW_TAG_STICKY;
  if (!border->sticky && !is_space_visible(cid, border->sid)) return;


  bool shown = false;
  SLSWindowIsOrderedIn(cid, border->target_wid, &shown);
  if (!shown && !border->is_proxy) {
    border_hide(border);
    return;
  } 

  int level = window_level(cid, border->target_wid);
  int sub_level = window_sub_level(cid, border->target_wid);

  CGRect pieces[BORDER_MAX_PIECES];
  int num_pieces = border_layout_pieces(border, frame, settings, pieces);

  if (border->num_pieces && border->num_pieces != num_pieces) {
    border_destroy_window(border);
  }

  if (!border->num_pieces) {
    border_create_windows(border,
                          frame,
                          pieces,
                          num_pieces,
                          border->is_proxy,
                          settings->hidpi  );
  }

  bool disabled_update = false;
  if (!CGRectEqualToRect(frame, border->frame)) {
    disabled_update = true;
    SLSDisableUpdate(cid);

    for (int i = 0; i < border->num_pieces; i++) {
      border->pieces[i] = pieces[i];
      CGRect shape = { CGPointZero, pieces[i].size };
      CGPoint origin = border_piece_origin(border, i);
      CFTypeRef frame_region;
      CGSNewRegionWithRect(&shape, &frame_region);

      SLSWindowFreezeWithOptions(border->cid, border->wids[i], NULL);
      SLSSetWindowShape(border->cid,
                        border->wids[i],
                        origin.x,
                        origin.y,
                        frame_region    );
      CFRelease(frame_region);
    }

    border->needs_redraw = true;
    border->frame = frame;
  }

  if (border->needs_redraw) border_draw(border, frame, settings);

  CFTypeRef transaction = SLSTransactionCreate(cid);
  if (!transaction) {
    if (disabled_update) SLSReenableUpdate(cid);
    return;
  }

  for (int i = 0; i < border->num_pieces; i++) {
    uint32_t wid = border->wids[i];
    CGPoint origin = border_piece_origin(border, i);
    SLSTransactionMoveWindowWithGroup(transaction, wid, origin);

    if (!border->is_proxy) {
      CGAffineTransform transform = CGAffineTransformIdentity;
      transform.tx = -origin.x;
      transform.ty = -origin.y;
      SLSTransactionSetWindowTransform(transaction, wid, 0, 0, transform);
    }
    SLSTransactionSetWindowLevel(transaction, wid, level);
    SLSTransactionSetWindowSubLevel(transaction, wid, sub_level);
    SLSTransactionOrderWindow(transaction,
                              wid,
                              settings->border_order,
                              border->target_wid      );
  }
  SLSTransactionCommit(transaction, 0);
  CFRelease(transaction);

  uint64_t set_tags = (1ULL << 1) | (1ULL << 9);
  uint64_t clear_tags = 0;

  if (border->sticky) {
    set_tags |= WINDOW_TAG_STICKY;
    clear_tags |= (1ULL << 45);
  }

  for (int i = 0; i < border->num_pieces; i++) {
    SLSSetWindowTags(cid, border->wids[i], &set_tags, 0x40);
    SLSClearWindowTags(cid, border->wids[i], &clear_tags, 0x40);
  }

  if (disabled_update) SLSReenableUpdate(cid);
}

static void* border_update_async_proc(void* context) {
  struct {
    struct border* border;
    struct settings settings;
  }* payload = context;

  pthread_mutex_lock(&payload->border->mutex);
  border_update_internal(payload->border, &payload->settings);
  pthread_mutex_unlock(&payload->border->mutex);
  free(payload);
  return NULL;
}

void border_init(struct border* border, int cid) {
  memset(border, 0, sizeof(struct border));
  pthread_mutexattr_t mattr;
  pthread_mutexattr_init(&mattr);
  pthread_mutexattr_settype(&mattr, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&border->mutex, &mattr);
  animation_init(&border->animation);
  if (cid) border->cid = cid;
  else border->cid = SLSMainConnectionID();
}

struct border* border_create() {
  struct border* border = malloc(sizeof(struct border));
  int cid = 0;
  SLSNewConnection(0, &cid);
  border_init(border, cid);
  return border;
}

void border_destroy(struct border* border) {
  border_hide(border);
  dispatch_async(dispatch_get_main_queue(), ^{
    pthread_mutex_lock(&border->mutex);
    border_destroy_window(border);
    if (border->proxy) border_destroy(border->proxy);
    animation_stop(&border->animation);
    if (!border->is_proxy && border->cid != SLSMainConnectionID())
      SLSReleaseConnection(border->cid);
    pthread_mutex_unlock(&border->mutex);
    free(border);
  });
}

void border_move(struct border* border) {
  pthread_mutex_lock(&border->mutex);
  if (border->external_proxy_wid) {
    pthread_mutex_unlock(&border->mutex);
    return;
  }
  pthread_mutex_unlock(&border->mutex);

  struct settings* settings = border_get_settings(border);
  dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_HIGH, 0), ^{
    pthread_mutex_lock(&border->mutex);
    CGRect window_frame;
    SLSGetWindowBounds(border->cid, border->target_wid, &window_frame);
    CGPoint origin = { .x = window_frame.origin.x
                            - settings->border_width
                            - BORDER_PADDING,
                       .y = window_frame.origin.y
                            - settings->border_width
                            - BORDER_PADDING          };

    border->target_bounds = window_frame;
    border->origin = origin;
    CFTypeRef transaction = SLSTransactionCreate(border->cid);
    if (transaction) {
      for (int i = 0; i < border->num_pieces; i++) {
        SLSTransactionMoveWindowWithGroup(transaction,
                                          border->wids[i],
                                          border_piece_origin(border, i));
      }
      SLSTransactionCommit(transaction, 0);
      CFRelease(transaction);
    }
    pthread_mutex_unlock(&border->mutex);
  });
}

void border_update(struct border* border, bool try_async) {
  pthread_mutex_lock(&border->mutex);
  struct settings* settings = border_get_settings(border);
  border_update_internal(border, settings);
  pthread_mutex_unlock(&border->mutex);
  return;

  if (!border->num_pieces || !try_async) {
    border_update_internal(border, settings);
    pthread_mutex_unlock(&border->mutex);
    return;
  }

  struct payload {
    struct border* border;
    struct settings settings;
  }* payload = malloc(sizeof(struct payload));

  payload->border = border;
  payload->settings = *settings;

  pthread_t thread;
  pthread_create(&thread, NULL, border_update_async_proc, payload);
  pthread_detach(thread);
  pthread_mutex_unlock(&border->mutex);
}

void border_hide(struct border* border) {
  pthread_mutex_lock(&border->mutex);
  if (border->num_pieces) {
    CFTypeRef transaction = SLSTransactionCreate(border->cid);
    if (transaction) {
      for (int i = 0; i < border->num_pieces; i++) {
        SLSTransactionOrderWindow(transaction,
                                  border->wids[i],
                                  0,
                                  border->target_wid);
      }
      SLSTransactionCommit(transaction, 0);
      CFRelease(transaction);
    }
  }
  pthread_mutex_unlock(&border->mutex);
}

void border_unhide(struct border* border) {
  pthread_mutex_lock(&border->mutex);
  if (border->too_small
      || border->external_proxy_wid
      || (!border->sticky && !is_space_visible(border->cid, border->sid))) {
    pthread_mutex_unlock(&border->mutex);
    return;
  }

  if (border->num_pieces) {
    struct settings* settings = border_get_settings(border);
    CFTypeRef transaction = SLSTransactionCreate(border->cid);
    if (transaction) {
      for (int i = 0; i < border->num_pieces; i++) {
        SLSTransactionOrderWindow(transaction,
                                  border->wids[i],
                                  settings->border_order,
                                  border->target_wid      );
      }
      SLSTransactionCommit(transaction, 0);
      CFRelease(transaction);
    }
  }
  pthread_mutex_unlock(&border->mutex);
}
