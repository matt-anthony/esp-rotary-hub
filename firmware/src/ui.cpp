#include "ui.h"
#include "constellation.h"
#include <math.h>

static lv_obj_t *scr_media = nullptr;
static lv_obj_t *scr_agent = nullptr;
static lv_obj_t *scr_blender = nullptr;
static lv_obj_t *scr_approval = nullptr;

// Media screen widgets (360x360 circular layout)
static lv_obj_t *m_img_art = nullptr;
static uint8_t *m_art_buf = nullptr;
static lv_img_dsc_t m_art_dsc;
static lv_obj_t *m_arc_vol = nullptr;
static lv_obj_t *m_lbl_app = nullptr;
static lv_obj_t *m_lbl_title = nullptr;
static lv_obj_t *m_lbl_artist = nullptr;
static lv_obj_t *m_wave_box = nullptr;
static lv_obj_t *m_wave_active = nullptr;
static lv_obj_t *m_wave_rest = nullptr;
static lv_obj_t *m_wave_thumb = nullptr;
static lv_point_t m_wave_pts[48];
static lv_point_t m_rest_pts[2];
static float m_wave_phase = 0.0f;
static float m_wave_amp = 0.0f;
static int m_media_progress = 0;
static bool m_media_playing = false;
static uint32_t m_accent_hex = 0x22D3EE;
static lv_obj_t *m_btn_play = nullptr;
static lv_obj_t *m_lbl_play = nullptr;
static lv_obj_t *m_lbl_vol = nullptr;
static lv_obj_t *m_btn_agent_pill = nullptr;
static lv_obj_t *m_lbl_agent_pill = nullptr;

// Agent Constellation screen widgets
static lv_obj_t *a_img_constellation = nullptr;
static lv_obj_t *a_dot_agy = nullptr;
static lv_obj_t *a_lbl_agy = nullptr;
static lv_obj_t *a_dot_claude = nullptr;
static lv_obj_t *a_lbl_claude = nullptr;
static lv_obj_t *a_card_focus = nullptr;
static lv_obj_t *a_lbl_focus_name = nullptr;
static lv_obj_t *a_lbl_focus_state = nullptr;
static lv_obj_t *a_lbl_focus_detail = nullptr;

// Approval screen widgets
static lv_obj_t *p_arc_ring = nullptr;
static lv_obj_t *p_lbl_platform = nullptr;
static lv_obj_t *p_lbl_tool = nullptr;
static lv_obj_t *p_lbl_detail = nullptr;
static lv_obj_t *p_btns[3] = {nullptr, nullptr, nullptr};

// Blender 3D navigation widgets
static lv_obj_t *b_arc_ring = nullptr;
static lv_obj_t *b_pad = nullptr;
static lv_obj_t *b_lbl_mode = nullptr;
static lv_obj_t *b_lbl_hint = nullptr;
static BlenderMode current_blender_mode = BLENDER_ORBIT;

static UiView current_view = VIEW_MEDIA;
static UiView prev_main_view = VIEW_MEDIA;
static AgentState current_agent_state = AGENT_IDLE;
static String active_platform = "antigravity";
static ApprovalRequest active_approval = {false, "", "", "", "", 0};

static UiMediaCmdCb cb_media = nullptr;
static UiApprovalDecisionCb cb_approval = nullptr;
static UiFocusIdeCb cb_focus = nullptr;
static UiBlenderCb cb_blender = nullptr;

// Color palette (Material 3 Expressive Wear OS pure-black OLED foundation)
static const uint32_t COL_BG        = 0x000000;
static const uint32_t COL_SURF      = 0x141A26;  // surfaceContainer
static const uint32_t COL_SURF_HIGH = 0x1E2738;  // surfaceContainerHigh
static const uint32_t COL_CARD      = 0x141A26;
static const uint32_t COL_CYAN      = 0x22D3EE;
static const uint32_t COL_BLUE      = 0x60A5FA;
static const uint32_t COL_GREEN     = 0x34D399;
static const uint32_t COL_AMBER     = 0xFBBF24;
static const uint32_t COL_RED       = 0xF87171;
static const uint32_t COL_MUTED     = 0x64748B;
static const uint32_t COL_TEXT      = 0xF8FAFC;
static const uint32_t COL_SUBTEXT   = 0x94A3B8;

// Global M3 Expressive overlays (top layer)
static lv_obj_t *toast_pill = nullptr;
static lv_obj_t *toast_dot = nullptr;
static lv_obj_t *toast_lbl = nullptr;
static unsigned long toast_hide_at = 0;
static bool toast_visible = false;

static lv_obj_t *vol_hud_pill = nullptr;
static lv_obj_t *vol_hud_lbl = nullptr;
static lv_obj_t *vol_hud_arc = nullptr;
static lv_obj_t *page_dots[3] = {nullptr, nullptr, nullptr};
static unsigned long vol_hud_hide_at = 0;
static bool vol_hud_visible = false;
static uint16_t agent_spin_deg = 0;

static void update_page_dots() {
  bool show = (current_view != VIEW_APPROVAL);
  for (int i = 0; i < 3; i++) {
    if (!page_dots[i]) continue;
    if (!show) {
      lv_obj_add_flag(page_dots[i], LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_obj_clear_flag(page_dots[i], LV_OBJ_FLAG_HIDDEN);
    bool active = ((int)current_view == i);
    lv_obj_set_size(page_dots[i], active ? 14 : 6, 6);
    lv_obj_set_style_bg_color(page_dots[i], lv_color_hex(active ? COL_TEXT : COL_MUTED), 0);
    lv_obj_set_style_bg_opa(page_dots[i], active ? LV_OPA_90 : LV_OPA_50, 0);
    // Keep curved 6 o'clock bezel positions centered on each dot
    const int xs[3] = {-18, 0, 18};
    const int ys[3] = {-10, -8, -10};
    lv_obj_align(page_dots[i], LV_ALIGN_BOTTOM_MID, xs[i], ys[i]);
  }
}

static lv_style_t style_spring_press;
static bool styles_inited = false;

static void init_expressive_styles() {
  if (styles_inited) return;
  styles_inited = true;
  lv_style_init(&style_spring_press);
  lv_style_set_transform_zoom(&style_spring_press, 238);  // ~93% springy press
  lv_style_set_transform_pivot_x(&style_spring_press, LV_PCT(50));
  lv_style_set_transform_pivot_y(&style_spring_press, LV_PCT(50));
}

static void apply_spring_press(lv_obj_t *obj) {
  lv_obj_add_style(obj, &style_spring_press, LV_STATE_PRESSED);
}

static void anim_set_y_cb(void *obj, int32_t v) {
  lv_obj_set_y((lv_obj_t *)obj, (lv_coord_t)v);
}

static void anim_set_opa_cb(void *obj, int32_t v) {
  lv_obj_set_style_opa((lv_obj_t *)obj, (lv_opa_t)v, 0);
}

static void show_toast(const char *msg, uint32_t accentCol) {
  if (!toast_pill || !toast_lbl || !toast_dot) return;
  lv_label_set_text(toast_lbl, msg);
  lv_obj_set_style_bg_color(toast_dot, lv_color_hex(accentCol), 0);
  lv_obj_set_style_bg_color(toast_pill, lv_color_hex(COL_SURF_HIGH), 0);
  lv_obj_clear_flag(toast_pill, LV_OBJ_FLAG_HIDDEN);
  toast_hide_at = millis() + 3500;

  if (!toast_visible) {
    toast_visible = true;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, toast_pill);
    lv_anim_set_values(&a, -44, 30);
    lv_anim_set_time(&a, 220);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, anim_set_y_cb);
    lv_anim_start(&a);
  }
}

static void hide_toast() {
  if (!toast_pill || !toast_visible) return;
  toast_visible = false;
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, toast_pill);
  lv_anim_set_values(&a, lv_obj_get_y(toast_pill), -44);
  lv_anim_set_time(&a, 180);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
  lv_anim_set_exec_cb(&a, anim_set_y_cb);
  lv_anim_start(&a);
}

static void on_toast_click(lv_event_t *e) {
  (void)e;
  hide_toast();
  if (!active_approval.active && current_view != VIEW_AGENT) {
    current_view = VIEW_AGENT;
    prev_main_view = VIEW_AGENT;
    update_page_dots();
    lv_scr_load_anim(scr_agent, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0, false);
  }
}

void ui_show_rotary_hud(int pct, const char *label, uint32_t colorHex) {
  vol_hud_hide_at = millis() + 1200;
  if (!vol_hud_pill || !vol_hud_lbl) return;

  // Wear OS right-edge PositionIndicator arc + compact badge
  if (vol_hud_arc) {
    lv_arc_set_value(vol_hud_arc, constrain(pct, 0, 100));
    lv_obj_set_style_arc_color(vol_hud_arc, lv_color_hex(colorHex), LV_PART_INDICATOR);
  }
  lv_label_set_text(vol_hud_lbl, label ? label : "");
  lv_obj_set_style_text_color(vol_hud_lbl, lv_color_hex(colorHex), 0);

  if (!vol_hud_visible) {
    vol_hud_visible = true;
    lv_obj_clear_flag(vol_hud_pill, LV_OBJ_FLAG_HIDDEN);
    if (vol_hud_arc) lv_obj_clear_flag(vol_hud_arc, LV_OBJ_FLAG_HIDDEN);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, vol_hud_pill);
    lv_anim_set_values(&a, 0, 255);
    lv_anim_set_time(&a, 140);
    lv_anim_set_exec_cb(&a, anim_set_opa_cb);
    lv_anim_start(&a);
  }
}

static void show_vol_hud(int vol, bool muted) {
  vol_hud_hide_at = millis() + 1000;
  if (m_arc_vol) {
    lv_obj_set_style_arc_width(m_arc_vol, 14, LV_PART_INDICATOR);
  }
  // On Media view, m_lbl_vol + thickened arc already display volume in-place
  if (current_view == VIEW_MEDIA) return;

  char buf[12];
  if (muted) snprintf(buf, sizeof(buf), "MUTE");
  else snprintf(buf, sizeof(buf), "%d%%", vol);
  ui_show_rotary_hud(vol, buf, muted ? COL_MUTED : m_accent_hex);
}

static void build_curved_arc_header(lv_obj_t *parent, const char *text, int radius, uint32_t colorHex) {
  if (!parent || !text || !text[0]) return;
  int len = (int)strlen(text);
  const float stepDeg = 4.6f;
  const float startDeg = -((float)(len - 1) * stepDeg) * 0.5f;
  for (int i = 0; i < len; i++) {
    if (text[i] == ' ') continue;
    float deg = startDeg + (float)i * stepDeg;
    float rad = (deg - 90.0f) * (3.14159265f / 180.0f);
    int x = (int)lroundf(cosf(rad) * (float)radius);
    int y = (int)lroundf(sinf(rad) * (float)radius);

    lv_obj_t *ch = lv_label_create(parent);
    char s[2] = {text[i], '\0'};
    lv_label_set_text(ch, s);
    lv_obj_set_style_text_font(ch, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ch, lv_color_hex(colorHex), 0);
    lv_obj_set_style_transform_pivot_x(ch, LV_PCT(50), 0);
    lv_obj_set_style_transform_pivot_y(ch, LV_PCT(50), 0);
    lv_obj_set_style_transform_angle(ch, (int16_t)lroundf(deg * 10.0f), 0);
    lv_obj_clear_flag(ch, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(ch, LV_ALIGN_CENTER, x, y);
  }
}

static void style_screen(lv_obj_t *scr) {
  lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
}

static void on_prev_click(lv_event_t *e) {
  (void)e;
  if (cb_media) cb_media("prev");
}

static void on_play_click(lv_event_t *e) {
  (void)e;
  if (cb_media) cb_media("toggle");
}

static void on_next_click(lv_event_t *e) {
  (void)e;
  if (cb_media) cb_media("next");
}

static void on_focus_click(lv_event_t *e) {
  (void)e;
  if (cb_focus) cb_focus(active_platform.c_str());
}

static void on_agent_pill_click(lv_event_t *e) {
  (void)e;
  if (current_view == VIEW_MEDIA) {
    ui_toggle_main_view();
  }
}

static void on_media_btn_click(lv_event_t *e) {
  (void)e;
  if (current_view == VIEW_AGENT || current_view == VIEW_BLENDER) {
    current_view = VIEW_MEDIA;
    prev_main_view = VIEW_MEDIA;
    update_page_dots();
    lv_scr_load_anim(scr_media, LV_SCR_LOAD_ANIM_MOVE_RIGHT, 160, 0, false);
  }
}

static void on_blender_snap_click(lv_event_t *e) {
  const char *viewName = (const char *)lv_event_get_user_data(e);
  if (cb_blender && viewName) cb_blender("snap", viewName, 0, 0);
}

static void on_blender_pad_event(lv_event_t *e) {
  static bool dragging = false;
  static lv_point_t lastPt = {0, 0};
  static unsigned long lastSendMs = 0;

  lv_event_code_t code = lv_event_get_code(e);
  lv_indev_t *indev = lv_indev_get_act();
  if (!indev) return;

  lv_point_t pt;
  lv_indev_get_point(indev, &pt);

  if (code == LV_EVENT_PRESSED) {
    dragging = true;
    lastPt = pt;
    lastSendMs = millis();
  } else if (code == LV_EVENT_PRESSING && dragging) {
    unsigned long now = millis();
    int dx = pt.x - lastPt.x;
    int dy = pt.y - lastPt.y;
    if ((abs(dx) >= 2 || abs(dy) >= 2) && (now - lastSendMs >= 28)) {
      lastPt = pt;
      lastSendMs = now;
      if (cb_blender) cb_blender("drag", ui_get_blender_mode_str(), dx, dy);
    }
  } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    if (dragging) {
      dragging = false;
      if (cb_blender) cb_blender("end", ui_get_blender_mode_str(), 0, 0);
    }
  }
}

static void on_approval_btn_click(lv_event_t *e) {
  int idx = (int)(intptr_t)lv_event_get_user_data(e);
  active_approval.selectedOption = idx;
  ui_approval_confirm();
}

static void update_approval_selection_styles() {
  const uint32_t selColors[3] = {COL_GREEN, COL_RED, COL_BLUE};
  int sel = constrain(active_approval.selectedOption, 0, 2);
  uint32_t ringCol = selColors[sel];
  if (p_arc_ring) {
    lv_obj_set_style_arc_color(p_arc_ring, lv_color_hex(ringCol), LV_PART_INDICATOR);
  }
  if (p_lbl_platform) {
    lv_obj_set_style_text_color(p_lbl_platform, lv_color_hex(ringCol), 0);
  }
  for (int i = 0; i < 3; i++) {
    if (!p_btns[i]) continue;
    if (i == active_approval.selectedOption) {
      lv_obj_set_style_radius(p_btns[i], LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_border_width(p_btns[i], 2, 0);
      lv_obj_set_style_border_color(p_btns[i], lv_color_hex(0xFFFFFF), 0);
      lv_obj_set_style_bg_opa(p_btns[i], LV_OPA_COVER, 0);
    } else {
      lv_obj_set_style_radius(p_btns[i], 14, 0);
      lv_obj_set_style_border_width(p_btns[i], 0, 0);
      lv_obj_set_style_bg_opa(p_btns[i], LV_OPA_40, 0);
    }
  }
}

static uint32_t brighten_hex(uint8_t r, uint8_t g, uint8_t b) {
  // Ensure dynamic Material color has vivid contrast on dark OLED/IPS backgrounds
  int mx = max((int)r, max((int)g, (int)b));
  if (mx < 140) {
    float boost = 190.0f / (float)max(mx, 1);
    r = (uint8_t)min(255, (int)(r * boost + 35));
    g = (uint8_t)min(255, (int)(g * boost + 35));
    b = (uint8_t)min(255, (int)(b * boost + 35));
  }
  return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static void refresh_constellation_overlay();

static void media_wave_timer_cb(lv_timer_t *t) {
  (void)t;

  // Auto-dismiss floating M3 toast & volume HUD
  unsigned long now = millis();
  if (toast_visible && now >= toast_hide_at) {
    hide_toast();
  }
  if (vol_hud_hide_at > 0 && now >= vol_hud_hide_at) {
    vol_hud_hide_at = 0;
    if (vol_hud_visible) {
      vol_hud_visible = false;
      lv_obj_add_flag(vol_hud_pill, LV_OBJ_FLAG_HIDDEN);
      if (vol_hud_arc) lv_obj_add_flag(vol_hud_arc, LV_OBJ_FLAG_HIDDEN);
    }
    if (m_arc_vol) {
      lv_obj_set_style_arc_width(m_arc_vol, 10, LV_PART_INDICATOR);
    }
  }

  // Animate the Agent Constellation turning dial at 25fps when active
  if (current_view == VIEW_AGENT && a_img_constellation) {
    constellation_render(now);
    refresh_constellation_overlay();
    lv_obj_invalidate(a_img_constellation);
  }

  if (!m_wave_active || !m_wave_rest || !m_wave_thumb) return;
  if (current_view != VIEW_MEDIA) return;

  // Smoothly ease amplitude between 4.2px (playing) and 0px (paused straight line)
  float targetAmp = m_media_playing ? 4.2f : 0.0f;
  m_wave_amp += (targetAmp - m_wave_amp) * 0.25f;
  if (fabsf(targetAmp - m_wave_amp) < 0.08f) m_wave_amp = targetAmp;

  if (m_media_playing) {
    m_wave_phase += 0.24f;
    if (m_wave_phase > 62.8318f) m_wave_phase -= 62.8318f;
  }

  const int totalW = 196;
  const int midY = 9;
  int splitX = (totalW * constrain(m_media_progress, 0, 100)) / 100;
  if (splitX < 4) splitX = 4;

  // Build active wavy segment (0 .. splitX)
  const int numPts = 42;
  for (int i = 0; i < numPts; i++) {
    float frac = (float)i / (float)(numPts - 1);
    int px = (int)(frac * splitX);
    float py = (float)midY + m_wave_amp * sinf((float)px * 0.23f - m_wave_phase);
    m_wave_pts[i].x = (lv_coord_t)px;
    m_wave_pts[i].y = (lv_coord_t)lroundf(py);
  }
  lv_line_set_points(m_wave_active, m_wave_pts, numPts);

  // Straight remaining track (splitX + 4 .. totalW)
  m_rest_pts[0].x = (lv_coord_t)min(totalW, splitX + 4);
  m_rest_pts[0].y = midY;
  m_rest_pts[1].x = totalW;
  m_rest_pts[1].y = midY;
  lv_line_set_points(m_wave_rest, m_rest_pts, 2);

  // Expressive vertical thumb pill
  lv_obj_set_pos(m_wave_thumb, splitX - 2, 2);
}

static void build_media_screen() {
  scr_media = lv_obj_create(nullptr);
  style_screen(scr_media);

  // Full-bleed album artwork background (180x180 upscaled 2x -> 360x360)
  m_art_buf = (uint8_t *)ps_malloc(ART_BYTES);
  if (m_art_buf) {
    memset(m_art_buf, 0, ART_BYTES);
    m_art_dsc.header.always_zero = 0;
    m_art_dsc.header.w = ART_WIDTH;
    m_art_dsc.header.h = ART_HEIGHT;
    m_art_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
    m_art_dsc.data_size = ART_BYTES;
    m_art_dsc.data = m_art_buf;

    m_img_art = lv_img_create(scr_media);
    lv_img_set_src(m_img_art, &m_art_dsc);
    lv_img_set_antialias(m_img_art, false);
    lv_img_set_zoom(m_img_art, 768);  // 3.0x scale: 120x120 -> 360x360
    lv_obj_center(m_img_art);
    lv_obj_clear_flag(m_img_art, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(m_img_art, LV_OBJ_FLAG_HIDDEN);

    // Wear OS scrim vignette over album art so typography always pops
    lv_obj_t *scrim = lv_obj_create(scr_media);
    lv_obj_set_size(scrim, 360, 360);
    lv_obj_center(scrim);
    lv_obj_set_style_radius(scrim, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(scrim, 0, 0);
    lv_obj_set_style_bg_color(scrim, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_grad_color(scrim, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_grad_dir(scrim, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(scrim, LV_OPA_40, 0);
    lv_obj_clear_flag(scrim, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  }

  // Outer volume arc (344x344 for 360x360 round panel)
  m_arc_vol = lv_arc_create(scr_media);
  lv_obj_set_size(m_arc_vol, 344, 344);
  lv_obj_center(m_arc_vol);
  lv_arc_set_rotation(m_arc_vol, 135);
  lv_arc_set_bg_angles(m_arc_vol, 0, 270);
  lv_arc_set_range(m_arc_vol, 0, 100);
  lv_arc_set_value(m_arc_vol, 35);
  lv_obj_remove_style(m_arc_vol, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(m_arc_vol, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(m_arc_vol, 10, LV_PART_MAIN);
  lv_obj_set_style_arc_width(m_arc_vol, 10, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(m_arc_vol, lv_color_hex(0x1E293B), LV_PART_MAIN);
  lv_obj_set_style_arc_color(m_arc_vol, lv_color_hex(COL_CYAN), LV_PART_INDICATOR);

  // Wear OS curved top bezel header ("NOW PLAYING")
  build_curved_arc_header(scr_media, "NOW PLAYING", 156, COL_MUTED);

  // Top app badge
  m_lbl_app = lv_label_create(scr_media);
  lv_label_set_text(m_lbl_app, "MAC MEDIA");
  lv_obj_set_style_text_font(m_lbl_app, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(m_lbl_app, lv_color_hex(COL_CYAN), 0);
  lv_obj_align(m_lbl_app, LV_ALIGN_TOP_MID, 0, 40);

  // Compact live coding-agent status pill (tonal M3 chip)
  m_btn_agent_pill = lv_btn_create(scr_media);
  lv_obj_set_size(m_btn_agent_pill, 148, 24);
  lv_obj_set_style_radius(m_btn_agent_pill, 12, 0);
  lv_obj_set_style_bg_color(m_btn_agent_pill, lv_color_hex(COL_SURF_HIGH), 0);
  lv_obj_set_style_bg_opa(m_btn_agent_pill, LV_OPA_80, 0);
  lv_obj_set_style_border_width(m_btn_agent_pill, 0, 0);
  lv_obj_align(m_btn_agent_pill, LV_ALIGN_TOP_MID, 0, 64);
  lv_obj_set_ext_click_area(m_btn_agent_pill, 12);
  lv_obj_add_event_cb(m_btn_agent_pill, on_agent_pill_click, LV_EVENT_CLICKED, nullptr);
  apply_spring_press(m_btn_agent_pill);

  m_lbl_agent_pill = lv_label_create(m_btn_agent_pill);
  lv_label_set_text(m_lbl_agent_pill, "AGENT: IDLE");
  lv_obj_set_style_text_font(m_lbl_agent_pill, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(m_lbl_agent_pill, lv_color_hex(COL_SUBTEXT), 0);
  lv_obj_center(m_lbl_agent_pill);

  // Track title (scrolling marquee)
  m_lbl_title = lv_label_create(scr_media);
  lv_label_set_long_mode(m_lbl_title, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_set_width(m_lbl_title, 260);
  lv_obj_set_style_text_align(m_lbl_title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(m_lbl_title, &lv_font_montserrat_20, 0);
  lv_obj_set_style_text_color(m_lbl_title, lv_color_hex(COL_TEXT), 0);
  lv_label_set_text(m_lbl_title, "Waiting for Mac...");
  lv_obj_align(m_lbl_title, LV_ALIGN_CENTER, 0, -64);

  // Artist
  m_lbl_artist = lv_label_create(scr_media);
  lv_label_set_long_mode(m_lbl_artist, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_set_width(m_lbl_artist, 240);
  lv_obj_set_style_text_align(m_lbl_artist, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(m_lbl_artist, &lv_font_montserrat_16, 0);
  lv_obj_set_style_text_color(m_lbl_artist, lv_color_hex(COL_SUBTEXT), 0);
  lv_label_set_text(m_lbl_artist, "Run rotary_daemon.py");
  lv_obj_align(m_lbl_artist, LV_ALIGN_CENTER, 0, -30);

  // Material 3 Expressive wavy playback timeline
  m_wave_box = lv_obj_create(scr_media);
  lv_obj_set_size(m_wave_box, 200, 18);
  lv_obj_set_style_bg_opa(m_wave_box, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(m_wave_box, 0, 0);
  lv_obj_set_style_pad_all(m_wave_box, 0, 0);
  lv_obj_clear_flag(m_wave_box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_align(m_wave_box, LV_ALIGN_CENTER, 0, 0);

  m_wave_rest = lv_line_create(m_wave_box);
  lv_obj_set_style_line_width(m_wave_rest, 3, 0);
  lv_obj_set_style_line_color(m_wave_rest, lv_color_hex(0x334155), 0);
  lv_obj_set_style_line_rounded(m_wave_rest, true, 0);

  m_wave_active = lv_line_create(m_wave_box);
  lv_obj_set_style_line_width(m_wave_active, 4, 0);
  lv_obj_set_style_line_color(m_wave_active, lv_color_hex(COL_CYAN), 0);
  lv_obj_set_style_line_rounded(m_wave_active, true, 0);

  m_wave_thumb = lv_obj_create(m_wave_box);
  lv_obj_set_size(m_wave_thumb, 4, 14);
  lv_obj_set_style_radius(m_wave_thumb, 2, 0);
  lv_obj_set_style_border_width(m_wave_thumb, 0, 0);
  lv_obj_set_style_bg_color(m_wave_thumb, lv_color_hex(COL_TEXT), 0);
  lv_obj_clear_flag(m_wave_thumb, LV_OBJ_FLAG_CLICKABLE);

  lv_timer_create(media_wave_timer_cb, 40, nullptr);

  // Media control buttons: Prev, Play/Pause, Next (with springy M3 press)
  lv_obj_t *btn_prev = lv_btn_create(scr_media);
  lv_obj_set_size(btn_prev, 56, 56);
  lv_obj_set_style_radius(btn_prev, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(btn_prev, lv_color_hex(COL_SURF), 0);
  lv_obj_set_style_border_width(btn_prev, 0, 0);
  lv_obj_align(btn_prev, LV_ALIGN_CENTER, -84, 52);
  lv_obj_set_ext_click_area(btn_prev, 10);
  lv_obj_add_event_cb(btn_prev, on_prev_click, LV_EVENT_CLICKED, nullptr);
  apply_spring_press(btn_prev);
  lv_obj_t *lbl_prev = lv_label_create(btn_prev);
  lv_label_set_text(lbl_prev, LV_SYMBOL_PREV);
  lv_obj_set_style_text_font(lbl_prev, &lv_font_montserrat_20, 0);
  lv_obj_center(lbl_prev);

  m_btn_play = lv_btn_create(scr_media);
  lv_obj_set_size(m_btn_play, 72, 72);
  lv_obj_set_style_radius(m_btn_play, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(m_btn_play, lv_color_hex(COL_CYAN), 0);
  lv_obj_set_style_border_width(m_btn_play, 0, 0);
  lv_obj_align(m_btn_play, LV_ALIGN_CENTER, 0, 52);
  lv_obj_add_event_cb(m_btn_play, on_play_click, LV_EVENT_CLICKED, nullptr);
  apply_spring_press(m_btn_play);
  m_lbl_play = lv_label_create(m_btn_play);
  lv_label_set_text(m_lbl_play, LV_SYMBOL_PLAY);
  lv_obj_set_style_text_color(m_lbl_play, lv_color_hex(COL_BG), 0);
  lv_obj_set_style_text_font(m_lbl_play, &lv_font_montserrat_28, 0);
  lv_obj_center(m_lbl_play);

  lv_obj_t *btn_next = lv_btn_create(scr_media);
  lv_obj_set_size(btn_next, 56, 56);
  lv_obj_set_style_radius(btn_next, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(btn_next, lv_color_hex(COL_SURF), 0);
  lv_obj_set_style_border_width(btn_next, 0, 0);
  lv_obj_align(btn_next, LV_ALIGN_CENTER, 84, 52);
  lv_obj_set_ext_click_area(btn_next, 10);
  lv_obj_add_event_cb(btn_next, on_next_click, LV_EVENT_CLICKED, nullptr);
  apply_spring_press(btn_next);
  lv_obj_t *lbl_next = lv_label_create(btn_next);
  lv_label_set_text(lbl_next, LV_SYMBOL_NEXT);
  lv_obj_set_style_text_font(lbl_next, &lv_font_montserrat_20, 0);
  lv_obj_center(lbl_next);

  // Bottom volume readout (safely inside circular chord)
  m_lbl_vol = lv_label_create(scr_media);
  lv_label_set_text(m_lbl_vol, "VOL --%");
  lv_obj_set_style_text_font(m_lbl_vol, &lv_font_montserrat_20, 0);
  lv_obj_set_style_text_color(m_lbl_vol, lv_color_hex(COL_TEXT), 0);
  lv_obj_align(m_lbl_vol, LV_ALIGN_BOTTOM_MID, 0, -38);
}

static void refresh_constellation_overlay() {
  // Update dual status bar: Antigravity + Claude Code always visible
  const ConstellationAgent *agy = constellation_get_by_platform("antigravity");
  const ConstellationAgent *cl  = constellation_get_by_platform("claude-code");
  if (agy && a_dot_agy && a_lbl_agy) {
    uint32_t c = constellation_state_color(agy->state);
    lv_obj_set_style_bg_color(a_dot_agy, lv_color_hex(c), 0);
    lv_obj_set_style_text_color(a_lbl_agy, lv_color_hex(c), 0);
  }
  if (cl && a_dot_claude && a_lbl_claude) {
    uint32_t c = constellation_state_color(cl->state);
    lv_obj_set_style_bg_color(a_dot_claude, lv_color_hex(c), 0);
    lv_obj_set_style_text_color(a_lbl_claude, lv_color_hex(c), 0);
  }

  // Update large Montserrat focused-agent card + colored live scrolling activity ticker
  const ConstellationAgent *fa = constellation_get_focused();
  if (fa && a_lbl_focus_name && a_lbl_focus_state && a_lbl_focus_detail) {
    uint32_t fc = constellation_state_color(fa->state);
    static String lastName, lastState, lastFeed;
    String nm = fa->name;
    String st = constellation_state_label(fa->state);
    String feed = fa->liveFeed.length() ? fa->liveFeed : (fa->nextText.length() ? fa->nextText : "Click to focus IDE");
    if (nm != lastName) {
      lastName = nm;
      lv_label_set_text(a_lbl_focus_name, nm.c_str());
    }
    if (st != lastState) {
      lastState = st;
      lv_label_set_text(a_lbl_focus_state, st.c_str());
      lv_obj_set_style_text_color(a_lbl_focus_state, lv_color_hex(fc), 0);
      lv_obj_set_style_text_color(a_lbl_focus_detail, lv_color_hex(fc), 0);
      if (a_card_focus) {
        lv_obj_set_style_border_color(a_card_focus, lv_color_hex(fc), 0);
      }
    }
    if (feed != lastFeed) {
      lastFeed = feed;
      lv_label_set_text(a_lbl_focus_detail, feed.c_str());
    }
  }
}

static void on_constellation_focus_click(lv_event_t *e) {
  (void)e;
  constellation_click_flash();
  const ConstellationAgent *fa = constellation_get_focused();
  if (cb_focus) cb_focus(fa ? fa->platform.c_str() : active_platform.c_str());
}

static void build_agent_screen() {
  scr_agent = lv_obj_create(nullptr);
  style_screen(scr_agent);

  constellation_init();
  a_img_constellation = lv_img_create(scr_agent);
  lv_img_set_src(a_img_constellation, constellation_get_img_dsc());
  lv_obj_center(a_img_constellation);
  lv_obj_clear_flag(a_img_constellation, LV_OBJ_FLAG_CLICKABLE);

  // Dual live status pill tucked cleanly under the curved "AGENTS" bezel header
  // (redundant MEDIA pill removed to open up the upper clock face & spokes)
  lv_obj_t *dual = lv_obj_create(scr_agent);
  lv_obj_set_size(dual, 198, 28);
  lv_obj_set_style_radius(dual, 14, 0);
  lv_obj_set_style_bg_color(dual, lv_color_hex(0x16100D), 0);
  lv_obj_set_style_bg_opa(dual, LV_OPA_80, 0);
  lv_obj_set_style_border_width(dual, 0, 0);
  lv_obj_set_style_pad_all(dual, 0, 0);
  lv_obj_clear_flag(dual, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_align(dual, LV_ALIGN_TOP_MID, 0, 42);

  a_dot_agy = lv_obj_create(dual);
  lv_obj_set_size(a_dot_agy, 10, 10);
  lv_obj_set_style_radius(a_dot_agy, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(a_dot_agy, 0, 0);
  lv_obj_align(a_dot_agy, LV_ALIGN_LEFT_MID, 14, 0);

  a_lbl_agy = lv_label_create(dual);
  lv_label_set_text(a_lbl_agy, "AGY");
  lv_obj_set_style_text_font(a_lbl_agy, &lv_font_montserrat_14, 0);
  lv_obj_align(a_lbl_agy, LV_ALIGN_LEFT_MID, 30, 0);

  a_dot_claude = lv_obj_create(dual);
  lv_obj_set_size(a_dot_claude, 10, 10);
  lv_obj_set_style_radius(a_dot_claude, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(a_dot_claude, 0, 0);
  lv_obj_align(a_dot_claude, LV_ALIGN_LEFT_MID, 96, 0);

  a_lbl_claude = lv_label_create(dual);
  lv_label_set_text(a_lbl_claude, "CLAUDE");
  lv_obj_set_style_text_font(a_lbl_claude, &lv_font_montserrat_14, 0);
  lv_obj_align(a_lbl_claude, LV_ALIGN_LEFT_MID, 112, 0);

  // Large, crisp Montserrat focused-agent card (pure dark Wear OS surface + state border)
  a_card_focus = lv_btn_create(scr_agent);
  lv_obj_set_size(a_card_focus, 208, 76);
  lv_obj_set_style_radius(a_card_focus, 22, 0);
  lv_obj_set_style_bg_color(a_card_focus, lv_color_hex(0x0F0B09), 0);
  lv_obj_set_style_bg_opa(a_card_focus, LV_OPA_90, 0);
  lv_obj_set_style_border_width(a_card_focus, 1, 0);
  lv_obj_set_style_border_color(a_card_focus, lv_color_hex(0x3A2E26), 0);
  lv_obj_set_style_border_opa(a_card_focus, LV_OPA_50, 0);
  lv_obj_set_style_shadow_width(a_card_focus, 0, 0);
  lv_obj_set_style_pad_all(a_card_focus, 4, 0);
  lv_obj_align(a_card_focus, LV_ALIGN_CENTER, 0, 62);
  lv_obj_add_event_cb(a_card_focus, on_constellation_focus_click, LV_EVENT_CLICKED, nullptr);
  apply_spring_press(a_card_focus);

  a_lbl_focus_name = lv_label_create(a_card_focus);
  lv_label_set_long_mode(a_lbl_focus_name, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_set_width(a_lbl_focus_name, 198);
  lv_obj_set_style_text_align(a_lbl_focus_name, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(a_lbl_focus_name, &lv_font_montserrat_20, 0);
  lv_obj_set_style_text_color(a_lbl_focus_name, lv_color_hex(0xFFFFFF), 0);
  lv_obj_align(a_lbl_focus_name, LV_ALIGN_TOP_MID, 0, 2);

  a_lbl_focus_state = lv_label_create(a_card_focus);
  lv_obj_set_style_text_font(a_lbl_focus_state, &lv_font_montserrat_14, 0);
  lv_obj_align(a_lbl_focus_state, LV_ALIGN_CENTER, 0, 2);

  a_lbl_focus_detail = lv_label_create(a_card_focus);
  lv_label_set_long_mode(a_lbl_focus_detail, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_set_width(a_lbl_focus_detail, 202);
  lv_obj_set_style_anim_speed(a_lbl_focus_detail, 32, 0);
  lv_obj_set_style_text_align(a_lbl_focus_detail, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(a_lbl_focus_detail, &lv_font_montserrat_16, 0);
  lv_obj_set_style_text_color(a_lbl_focus_detail, lv_color_hex(0xD97757), 0);
  lv_obj_align(a_lbl_focus_detail, LV_ALIGN_BOTTOM_MID, 0, -2);

  refresh_constellation_overlay();
}

static void build_approval_screen() {
  scr_approval = lv_obj_create(nullptr);
  style_screen(scr_approval);

  p_arc_ring = lv_arc_create(scr_approval);
  lv_obj_set_size(p_arc_ring, 344, 344);
  lv_obj_center(p_arc_ring);
  lv_arc_set_bg_angles(p_arc_ring, 0, 360);
  lv_arc_set_value(p_arc_ring, 100);
  lv_obj_remove_style(p_arc_ring, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(p_arc_ring, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(p_arc_ring, 10, LV_PART_MAIN);
  lv_obj_set_style_arc_width(p_arc_ring, 10, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(p_arc_ring, lv_color_hex(0x1E293B), LV_PART_MAIN);
  lv_obj_set_style_arc_color(p_arc_ring, lv_color_hex(COL_AMBER), LV_PART_INDICATOR);

  p_lbl_platform = lv_label_create(scr_approval);
  lv_label_set_long_mode(p_lbl_platform, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_set_width(p_lbl_platform, 156);
  lv_obj_set_style_text_align(p_lbl_platform, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(p_lbl_platform, "APPROVAL");
  lv_obj_set_style_text_font(p_lbl_platform, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(p_lbl_platform, lv_color_hex(COL_AMBER), 0);
  lv_obj_align(p_lbl_platform, LV_ALIGN_TOP_MID, 0, 44);

  p_lbl_tool = lv_label_create(scr_approval);
  lv_label_set_long_mode(p_lbl_tool, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_set_width(p_lbl_tool, 232);
  lv_obj_set_style_text_align(p_lbl_tool, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(p_lbl_tool, &lv_font_montserrat_20, 0);
  lv_obj_set_style_text_color(p_lbl_tool, lv_color_hex(COL_TEXT), 0);
  lv_label_set_text(p_lbl_tool, "run_command");
  lv_obj_align(p_lbl_tool, LV_ALIGN_CENTER, 0, -68);

  p_lbl_detail = lv_label_create(scr_approval);
  lv_label_set_long_mode(p_lbl_detail, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(p_lbl_detail, 244);
  lv_obj_set_style_max_height(p_lbl_detail, 66, 0);
  lv_obj_set_style_text_align(p_lbl_detail, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(p_lbl_detail, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(p_lbl_detail, lv_color_hex(0xCBD5E1), 0);
  lv_label_set_text(p_lbl_detail, "");
  lv_obj_align(p_lbl_detail, LV_ALIGN_CENTER, 0, -18);

  // Wear OS edge-hugging confirmation pills: big ALLOW / DENY + tonal IDE below
  const char *labels[3] = {"ALLOW", "DENY", "IDE"};
  const uint32_t colors[3] = {COL_GREEN, COL_RED, COL_BLUE};
  const int xs[3] = {-54, 54, 0};
  const int ys[3] = {-78, -78, -32};
  const int ws[3] = {98, 98, 86};
  const int hs[3] = {46, 46, 32};

  for (int i = 0; i < 3; i++) {
    p_btns[i] = lv_btn_create(scr_approval);
    lv_obj_set_size(p_btns[i], ws[i], hs[i]);
    lv_obj_set_style_radius(p_btns[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(p_btns[i], lv_color_hex(colors[i]), 0);
    lv_obj_align(p_btns[i], LV_ALIGN_BOTTOM_MID, xs[i], ys[i]);
    lv_obj_set_ext_click_area(p_btns[i], 8);
    lv_obj_add_event_cb(p_btns[i], on_approval_btn_click, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    apply_spring_press(p_btns[i]);

    lv_obj_t *lbl = lv_label_create(p_btns[i]);
    lv_label_set_text(lbl, labels[i]);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(0x000000), 0);
    lv_obj_center(lbl);
  }
  update_approval_selection_styles();
}

static void update_blender_mode_styles() {
  uint32_t col = (current_blender_mode == BLENDER_PAN) ? COL_AMBER : COL_CYAN;
  if (b_arc_ring) {
    lv_obj_set_style_arc_color(b_arc_ring, lv_color_hex(col), LV_PART_INDICATOR);
  }
  if (b_pad) {
    lv_obj_set_style_border_color(b_pad, lv_color_hex(col), 0);
  }
  if (b_lbl_mode) {
    lv_label_set_text(b_lbl_mode, current_blender_mode == BLENDER_PAN ? "PAN" : "ORBIT");
    lv_obj_set_style_text_color(b_lbl_mode, lv_color_hex(col), 0);
  }
  if (b_lbl_hint) {
    lv_label_set_text(b_lbl_hint, "DRAG: MOVE\nDIAL: ZOOM");
  }
}

static void make_snap_btn(lv_obj_t *parent, const char *txt, const char *snapKey, int xOff, int yOff, int w, int h) {
  lv_obj_t *btn = lv_btn_create(parent);
  lv_obj_set_size(btn, w, h);
  lv_obj_set_style_radius(btn, h / 2, 0);
  lv_obj_set_style_bg_color(btn, lv_color_hex(COL_SURF_HIGH), 0);
  lv_obj_set_style_border_width(btn, 0, 0);
  lv_obj_align(btn, LV_ALIGN_CENTER, xOff, yOff);
  lv_obj_set_ext_click_area(btn, 12);
  lv_obj_add_event_cb(btn, on_blender_snap_click, LV_EVENT_CLICKED, (void *)snapKey);
  apply_spring_press(btn);

  lv_obj_t *lbl = lv_label_create(btn);
  lv_label_set_text(lbl, txt);
  lv_obj_set_style_text_font(lbl, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(lbl, lv_color_hex(COL_TEXT), 0);
  lv_obj_center(lbl);
}

static void build_blender_screen() {
  scr_blender = lv_obj_create(nullptr);
  style_screen(scr_blender);

  b_arc_ring = lv_arc_create(scr_blender);
  lv_obj_set_size(b_arc_ring, 344, 344);
  lv_obj_center(b_arc_ring);
  lv_arc_set_bg_angles(b_arc_ring, 0, 360);
  lv_arc_set_value(b_arc_ring, 100);
  lv_obj_remove_style(b_arc_ring, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(b_arc_ring, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(b_arc_ring, 8, LV_PART_MAIN);
  lv_obj_set_style_arc_width(b_arc_ring, 8, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(b_arc_ring, lv_color_hex(0x1E293B), LV_PART_MAIN);
  lv_obj_set_style_arc_color(b_arc_ring, lv_color_hex(COL_CYAN), LV_PART_INDICATOR);

  // Top exit pill (tonal M3, larger hit target + extended click area)
  lv_obj_t *btn_media = lv_btn_create(scr_blender);
  lv_obj_set_size(btn_media, 96, 28);
  lv_obj_set_style_radius(btn_media, 14, 0);
  lv_obj_set_style_bg_color(btn_media, lv_color_hex(COL_SURF_HIGH), 0);
  lv_obj_set_style_border_width(btn_media, 1, 0);
  lv_obj_set_style_border_color(btn_media, lv_color_hex(0x334155), 0);
  lv_obj_align(btn_media, LV_ALIGN_TOP_MID, 0, 22);
  lv_obj_set_ext_click_area(btn_media, 12);
  lv_obj_add_event_cb(btn_media, on_media_btn_click, LV_EVENT_CLICKED, nullptr);
  apply_spring_press(btn_media);
  lv_obj_t *lbl_m = lv_label_create(btn_media);
  lv_label_set_text(lbl_m, "MEDIA >");
  lv_obj_set_style_text_font(lbl_m, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(lbl_m, lv_color_hex(COL_TEXT), 0);
  lv_obj_center(lbl_m);

  // Concentric radial snap-ring track tying TOP/FRONT/SIDE/ORTHO into the circular dial
  lv_obj_t *snap_ring = lv_obj_create(scr_blender);
  lv_obj_set_size(snap_ring, 256, 256);
  lv_obj_center(snap_ring);
  lv_obj_set_style_radius(snap_ring, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(snap_ring, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(snap_ring, 30, 0);
  lv_obj_set_style_border_color(snap_ring, lv_color_hex(0x0E1520), 0);
  lv_obj_set_style_outline_width(snap_ring, 1, 0);
  lv_obj_set_style_outline_color(snap_ring, lv_color_hex(0x1E293B), 0);
  lv_obj_clear_flag(snap_ring, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

  // Center circular touchpad (168x168) for 2D Orbit / Pan
  b_pad = lv_obj_create(scr_blender);
  lv_obj_set_size(b_pad, 168, 168);
  lv_obj_set_style_radius(b_pad, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(b_pad, lv_color_hex(COL_CARD), 0);
  lv_obj_set_style_border_width(b_pad, 2, 0);
  lv_obj_set_style_border_color(b_pad, lv_color_hex(COL_CYAN), 0);
  lv_obj_clear_flag(b_pad, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_center(b_pad);
  lv_obj_add_event_cb(b_pad, on_blender_pad_event, LV_EVENT_PRESSED, nullptr);
  lv_obj_add_event_cb(b_pad, on_blender_pad_event, LV_EVENT_PRESSING, nullptr);
  lv_obj_add_event_cb(b_pad, on_blender_pad_event, LV_EVENT_RELEASED, nullptr);
  lv_obj_add_event_cb(b_pad, on_blender_pad_event, LV_EVENT_PRESS_LOST, nullptr);

  b_lbl_mode = lv_label_create(b_pad);
  lv_obj_set_style_text_font(b_lbl_mode, &lv_font_montserrat_20, 0);
  lv_obj_align(b_lbl_mode, LV_ALIGN_CENTER, 0, -18);

  b_lbl_hint = lv_label_create(b_pad);
  lv_obj_set_style_text_align(b_lbl_hint, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(b_lbl_hint, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(b_lbl_hint, lv_color_hex(COL_SUBTEXT), 0);
  lv_obj_align(b_lbl_hint, LV_ALIGN_CENTER, 0, 14);

  // Cardinal radial view-snap ring (N=TOP, S=FRONT, E=SIDE, W=ORTHO)
  make_snap_btn(scr_blender, "TOP",   "top",    0,   -110, 56, 26);
  make_snap_btn(scr_blender, "FRONT", "front",  0,    110, 62, 26);
  make_snap_btn(scr_blender, "SIDE",  "side",   114,  0,   48, 34);
  make_snap_btn(scr_blender, "ORTHO", "ortho", -114,  0,   52, 34);

  lv_obj_t *lbl_foot = lv_label_create(scr_blender);
  lv_label_set_text(lbl_foot, "1X:PAN  ·  2X:FRAME");
  lv_obj_set_style_text_font(lbl_foot, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(lbl_foot, lv_color_hex(COL_MUTED), 0);
  lv_obj_align(lbl_foot, LV_ALIGN_CENTER, 0, 138);

  update_blender_mode_styles();
}

static void build_top_overlays() {
  lv_obj_t *top = lv_layer_top();

  // Floating M3 Expressive capsule toast notification
  toast_pill = lv_btn_create(top);
  lv_obj_set_size(toast_pill, 206, 36);
  lv_obj_set_style_radius(toast_pill, 18, 0);
  lv_obj_set_style_bg_color(toast_pill, lv_color_hex(COL_SURF_HIGH), 0);
  lv_obj_set_style_bg_opa(toast_pill, LV_OPA_90, 0);
  lv_obj_set_style_border_width(toast_pill, 0, 0);
  lv_obj_set_style_shadow_width(toast_pill, 14, 0);
  lv_obj_set_style_shadow_color(toast_pill, lv_color_hex(0x000000), 0);
  lv_obj_align(toast_pill, LV_ALIGN_TOP_MID, 0, -44);
  lv_obj_add_flag(toast_pill, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(toast_pill, on_toast_click, LV_EVENT_CLICKED, nullptr);
  apply_spring_press(toast_pill);

  toast_dot = lv_obj_create(toast_pill);
  lv_obj_set_size(toast_dot, 8, 8);
  lv_obj_set_style_radius(toast_dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(toast_dot, 0, 0);
  lv_obj_clear_flag(toast_dot, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_align(toast_dot, LV_ALIGN_LEFT_MID, 4, 0);

  toast_lbl = lv_label_create(toast_pill);
  lv_label_set_long_mode(toast_lbl, LV_LABEL_LONG_DOT);
  lv_obj_set_width(toast_lbl, 166);
  lv_obj_set_style_text_font(toast_lbl, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(toast_lbl, lv_color_hex(COL_TEXT), 0);
  lv_obj_align(toast_lbl, LV_ALIGN_LEFT_MID, 18, 0);

  // Wear OS right-edge PositionIndicator arc (2..4 o'clock) + compact badge
  vol_hud_arc = lv_arc_create(top);
  lv_obj_set_size(vol_hud_arc, 348, 348);
  lv_obj_center(vol_hud_arc);
  lv_arc_set_rotation(vol_hud_arc, 326);
  lv_arc_set_bg_angles(vol_hud_arc, 0, 68);
  lv_arc_set_range(vol_hud_arc, 0, 100);
  lv_arc_set_value(vol_hud_arc, 35);
  lv_obj_remove_style(vol_hud_arc, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(vol_hud_arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(vol_hud_arc, 6, LV_PART_MAIN);
  lv_obj_set_style_arc_width(vol_hud_arc, 6, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(vol_hud_arc, true, LV_PART_MAIN);
  lv_obj_set_style_arc_rounded(vol_hud_arc, true, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(vol_hud_arc, lv_color_hex(0x1E293B), LV_PART_MAIN);
  lv_obj_set_style_arc_color(vol_hud_arc, lv_color_hex(COL_CYAN), LV_PART_INDICATOR);
  lv_obj_add_flag(vol_hud_arc, LV_OBJ_FLAG_HIDDEN);

  vol_hud_pill = lv_obj_create(top);
  lv_obj_set_size(vol_hud_pill, 62, 26);
  lv_obj_set_style_radius(vol_hud_pill, 13, 0);
  lv_obj_set_style_bg_color(vol_hud_pill, lv_color_hex(COL_SURF_HIGH), 0);
  lv_obj_set_style_bg_opa(vol_hud_pill, LV_OPA_90, 0);
  lv_obj_set_style_border_width(vol_hud_pill, 0, 0);
  lv_obj_clear_flag(vol_hud_pill, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_align(vol_hud_pill, LV_ALIGN_RIGHT_MID, -16, 0);
  lv_obj_add_flag(vol_hud_pill, LV_OBJ_FLAG_HIDDEN);

  vol_hud_lbl = lv_label_create(vol_hud_pill);
  lv_label_set_text(vol_hud_lbl, "35%");
  lv_obj_set_style_text_font(vol_hud_lbl, &lv_font_montserrat_12, 0);
  lv_obj_center(vol_hud_lbl);

  // Wear OS curved HorizontalPageIndicator dots at 6 o'clock bezel
  for (int i = 0; i < 3; i++) {
    page_dots[i] = lv_obj_create(top);
    lv_obj_set_size(page_dots[i], 6, 6);
    lv_obj_set_style_radius(page_dots[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(page_dots[i], 0, 0);
    lv_obj_clear_flag(page_dots[i], LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  }
  update_page_dots();
}

void ui_init(UiMediaCmdCb mediaCb, UiApprovalDecisionCb approvalCb, UiFocusIdeCb focusCb, UiBlenderCb blenderCb) {
  cb_media = mediaCb;
  cb_approval = approvalCb;
  cb_focus = focusCb;
  cb_blender = blenderCb;

  init_expressive_styles();
  build_media_screen();
  build_agent_screen();
  build_blender_screen();
  build_approval_screen();
  build_top_overlays();

  current_view = VIEW_MEDIA;
  prev_main_view = VIEW_MEDIA;
  update_page_dots();
  lv_scr_load(scr_media);
}

void ui_set_connected(bool connected) {
  if (!connected) {
    lv_label_set_text(m_lbl_app, "USB WAITING");
    lv_obj_set_style_text_color(m_lbl_app, lv_color_hex(COL_MUTED), 0);
  }
}

void ui_update_volume_local(int vol, bool muted, bool showHud) {
  if (vol < 0) vol = 0;
  if (vol > 100) vol = 100;
  lv_arc_set_value(m_arc_vol, vol);
  if (muted) {
    lv_label_set_text(m_lbl_vol, "MUTED");
    lv_obj_set_style_arc_color(m_arc_vol, lv_color_hex(COL_MUTED), LV_PART_INDICATOR);
  } else {
    lv_label_set_text_fmt(m_lbl_vol, "VOL %d%%", vol);
    lv_obj_set_style_arc_color(m_arc_vol, lv_color_hex(m_accent_hex), LV_PART_INDICATOR);
  }
  if (showHud) {
    show_vol_hud(vol, muted);
  }
}

void ui_update_media(const MediaInfo &info) {
  m_media_playing = info.playing;
  m_media_progress = constrain(info.progress, 0, 100);
  if (info.accentR || info.accentG || info.accentB) {
    m_accent_hex = brighten_hex(info.accentR, info.accentG, info.accentB);
  } else {
    m_accent_hex = COL_CYAN;
  }

  String appUpper = info.app.length() ? info.app : "MAC MEDIA";
  appUpper.toUpperCase();
  lv_label_set_text(m_lbl_app, appUpper.c_str());
  lv_obj_set_style_text_color(m_lbl_app, lv_color_hex(info.playing ? m_accent_hex : COL_SUBTEXT), 0);

  lv_label_set_text(m_lbl_title, info.title.length() ? info.title.c_str() : "Nothing Playing");
  lv_label_set_text(m_lbl_artist, info.artist.length() ? info.artist.c_str() : "macOS Now Playing");

  // Dynamic M3 Expressive theming + Play/Pause shape morph (squircle when playing, circle when paused)
  lv_obj_set_style_line_color(m_wave_active, lv_color_hex(m_accent_hex), 0);
  lv_obj_set_style_bg_color(m_btn_play, lv_color_hex(m_accent_hex), 0);
  lv_obj_set_style_radius(m_btn_play, info.playing ? 22 : LV_RADIUS_CIRCLE, 0);
  lv_label_set_text(m_lbl_play, info.playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
  ui_update_volume_local(info.volume, info.muted);
}

void ui_update_agent(const AgentInfo &info) {
  current_agent_state = info.state;
  if (info.platform.length()) active_platform = info.platform;

  uint32_t col = COL_MUTED;
  const char *stateTxt = "IDLE";
  ConstellationState cState = CSTATE_IDLE;
  switch (info.state) {
    case AGENT_WORKING: col = 0xD97757; stateTxt = "WORKING"; cState = CSTATE_WORKING;  break;
    case AGENT_DONE:    col = 0x8FBF7F; stateTxt = "DONE";    cState = CSTATE_DONE;     break;
    case AGENT_ERROR:   col = COL_RED;  stateTxt = "ERROR";   cState = CSTATE_QUESTION; break;
    case AGENT_WAITING: col = 0xF2B84B; stateTxt = "WAITING"; cState = CSTATE_QUESTION; break;
    default:            col = 0x7A6F66; stateTxt = "IDLE";    cState = CSTATE_IDLE;     break;
  }

  // Push live agent update into the Constellation ring (subdivided per process/session)
  if (!(info.state == AGENT_IDLE && info.title == "Connected")) {
    constellation_upsert_single(info.sessionId, active_platform, cState,
                                info.title.length() ? info.title : active_platform,
                                info.detail);
  }

  // Update the compact status pill on the Media screen
  String shortPlat = active_platform;
  if (shortPlat == "antigravity") shortPlat = "AGY";
  else if (shortPlat == "claude-code") shortPlat = "CLAUDE";
  else shortPlat.toUpperCase();

  if (m_btn_agent_pill && m_lbl_agent_pill) {
    String pillTxt = shortPlat + ": " + String(stateTxt);
    lv_label_set_text(m_lbl_agent_pill, pillTxt.c_str());
    lv_obj_set_style_text_color(m_lbl_agent_pill, lv_color_hex(col), 0);
  }

  // Float a non-intrusive M3 capsule toast when on Media or Blender
  if (!active_approval.active && current_view != VIEW_AGENT &&
      (info.state == AGENT_DONE || info.state == AGENT_ERROR || info.state == AGENT_WAITING)) {
    String toastMsg = shortPlat + " · " + (info.title.length() ? info.title : String(stateTxt));
    show_toast(toastMsg.c_str(), col);
  }
}

void ui_show_approval(const ApprovalRequest &req) {
  active_approval = req;
  active_approval.active = true;
  active_approval.selectedOption = 0;  // Default to ALLOW
  if (req.platform.length()) active_platform = req.platform;

  String hdr = active_platform;
  hdr.toUpperCase();
  hdr += " APPROVAL";
  lv_label_set_text(p_lbl_platform, hdr.c_str());
  lv_label_set_text(p_lbl_tool, req.tool.length() ? req.tool.c_str() : "Action");
  lv_label_set_text(p_lbl_detail, req.detail.c_str());
  update_approval_selection_styles();

  if (current_view != VIEW_APPROVAL) {
    prev_main_view = current_view;
    current_view = VIEW_APPROVAL;
    update_page_dots();
    lv_scr_load_anim(scr_approval, LV_SCR_LOAD_ANIM_FADE_ON, 120, 0, false);
  }
}

void ui_clear_approval() {
  active_approval.active = false;
  if (current_view == VIEW_APPROVAL) {
    current_view = prev_main_view;
    update_page_dots();
    lv_obj_t *target = scr_media;
    if (current_view == VIEW_AGENT) target = scr_agent;
    else if (current_view == VIEW_BLENDER) target = scr_blender;
    lv_scr_load_anim(target, LV_SCR_LOAD_ANIM_FADE_ON, 120, 0, false);
  }
}

void ui_approval_move_selection(int delta) {
  if (!active_approval.active) return;
  int next = (active_approval.selectedOption + delta) % 3;
  if (next < 0) next += 3;
  active_approval.selectedOption = next;
  update_approval_selection_styles();
}

void ui_approval_confirm() {
  if (!active_approval.active) return;
  const char *decisions[3] = {"allow", "deny", "focus"};
  String idCopy = active_approval.id;
  const char *dec = decisions[constrain(active_approval.selectedOption, 0, 2)];
  ui_clear_approval();
  if (cb_approval) cb_approval(idCopy.c_str(), dec);
}

void ui_switch_main_view(int dir) {
  if (current_view == VIEW_APPROVAL) return;
  int step = (dir < 0) ? -1 : 1;
  int idx = (int)current_view;
  int next = (idx + step + 3) % 3;
  lv_scr_load_anim_t anim = (step > 0) ? LV_SCR_LOAD_ANIM_MOVE_LEFT : LV_SCR_LOAD_ANIM_MOVE_RIGHT;

  current_view = (UiView)next;
  prev_main_view = current_view;
  update_page_dots();
  lv_obj_t *target = scr_media;
  if (current_view == VIEW_AGENT) target = scr_agent;
  else if (current_view == VIEW_BLENDER) target = scr_blender;
  lv_scr_load_anim(target, anim, 160, 0, false);
}

void ui_toggle_main_view() {
  ui_switch_main_view(1);
}

void ui_blender_set_mode(BlenderMode mode) {
  current_blender_mode = mode;
  update_blender_mode_styles();
}

void ui_blender_cycle_mode() {
  current_blender_mode = (current_blender_mode == BLENDER_ORBIT) ? BLENDER_PAN : BLENDER_ORBIT;
  update_blender_mode_styles();
}

BlenderMode ui_get_blender_mode() { return current_blender_mode; }

const char *ui_get_blender_mode_str() {
  return (current_blender_mode == BLENDER_PAN) ? "pan" : "orbit";
}

uint8_t *ui_get_art_buffer() { return m_art_buf; }

void ui_commit_art() {
  if (!m_img_art || !m_art_buf) return;
  lv_obj_clear_flag(m_img_art, LV_OBJ_FLAG_HIDDEN);
  lv_img_set_src(m_img_art, &m_art_dsc);
  lv_obj_invalidate(m_img_art);
}

void ui_clear_art() {
  if (!m_img_art) return;
  lv_obj_add_flag(m_img_art, LV_OBJ_FLAG_HIDDEN);
}

UiView ui_get_current_view() { return current_view; }
AgentState ui_get_agent_state() { return current_agent_state; }
bool ui_is_approval_active() { return active_approval.active; }
const char *ui_get_active_platform() { return active_platform.c_str(); }
