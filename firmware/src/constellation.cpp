#include "constellation.h"
#include "board_config.h"
#include <math.h>

static constexpr float C_TAU = 6.2831853f;
static constexpr int CX = SCREEN_WIDTH / 2;
static constexpr int CY = SCREEN_HEIGHT / 2;
static constexpr int RS = SCREEN_WIDTH / 2 - 4;  // 176px

// Warm Obsidian / Terracotta palette from "Agent Constellation: Turning Dial"
static constexpr uint32_t CPAL_WORKING  = 0xD97757;
static constexpr uint32_t CPAL_QUESTION = 0xF2B84B;
static constexpr uint32_t CPAL_DONE     = 0x8FBF7F;
static constexpr uint32_t CPAL_IDLE     = 0x7A6F66;
static constexpr uint32_t CPAL_INK      = 0xF4EDE4;
static constexpr uint32_t CPAL_DIM      = 0xA39685;
static constexpr uint32_t CPAL_DARK     = 0x120E0B;

static lgfx::LGFX_Sprite canvas;
static uint16_t *bgCache = nullptr;
static lv_img_dsc_t imgDsc;
static bool inited = false;

static ConstellationAgent agents[MAX_CONSTELLATION_AGENTS];
static int agentCount = 0;
static bool hasLiveFeed = false;

static float rot = 0.0f;
static float rotTarget = 0.0f;
static int targetIdx = 0;
static int hubIdx = 0;

static bool flashActive = false;
static uint32_t flashStartMs = 0;
static uint32_t flashColor = CPAL_WORKING;
static constexpr uint32_t FLASH_MS = 850;

uint32_t constellation_state_color(ConstellationState s) {
  switch (s) {
    case CSTATE_WORKING:  return CPAL_WORKING;
    case CSTATE_QUESTION: return CPAL_QUESTION;
    case CSTATE_DONE:     return CPAL_DONE;
    default:              return CPAL_IDLE;
  }
}

static uint32_t stateColor(ConstellationState s) { return constellation_state_color(s); }

static float stateReady(ConstellationState s) {
  switch (s) {
    case CSTATE_QUESTION: return 1.0f;
    case CSTATE_DONE:     return 0.80f;
    case CSTATE_WORKING:  return 0.55f;
    default:              return 0.25f;
  }
}

const char *constellation_state_label(ConstellationState s) {
  switch (s) {
    case CSTATE_WORKING:  return "WORKING";
    case CSTATE_QUESTION: return "NEEDS ANSWER";
    case CSTATE_DONE:     return "DONE · READY";
    default:              return "IDLE";
  }
}

static uint16_t rgb888To565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

static uint16_t blend565(uint32_t fgHex, uint32_t bgHex, float alpha) {
  if (alpha < 0.0f) alpha = 0.0f;
  if (alpha > 1.0f) alpha = 1.0f;
  uint8_t fr = (fgHex >> 16) & 0xFF, fg = (fgHex >> 8) & 0xFF, fb = fgHex & 0xFF;
  uint8_t br = (bgHex >> 16) & 0xFF, bg = (bgHex >> 8) & 0xFF, bb = bgHex & 0xFF;
  uint8_t r = (uint8_t)(br + (fr - br) * alpha);
  uint8_t g = (uint8_t)(bg + (fg - bg) * alpha);
  uint8_t b = (uint8_t)(bb + (fb - bb) * alpha);
  return rgb888To565(r, g, b);
}

static float spanAngle() {
  return agentCount > 0 ? (C_TAU / (float)agentCount) : C_TAU;
}

static float agentAngle(int i) {
  return (float)i * spanAngle() + rot;
}

static float focusRotFor(int i) {
  return -(float)i * spanAngle();
}

static void seedMockupAgents() {
  // Seed 4 distinct process spokes (auto-replaced/augmented as real sessions report)
  agentCount = 4;
  hasLiveFeed = false;

  agents[0] = {"antigravity", "antigravity", "Antigravity", "Target main or dev?",
               "Target main or dev?  ·  Edit ui.cpp", CSTATE_QUESTION, 42, 0,
               {0}, 28.0f, 0.4f};
  agents[1] = {"claude-code", "claude-code", "Claude Code", "pytest test_api.py",
               "Bash: pytest test_api.py  ·  Edit api.py", CSTATE_WORKING, 19, 0,
               {0}, 18.0f, 1.9f};
  agents[2] = {"ag-docs", "antigravity", "Docs Agent", "Ready to review",
               "Updated README.md  ·  Turn complete", CSTATE_DONE, 95, 0,
               {0}, 24.0f, 3.4f};
  agents[3] = {"cc-build", "claude-code", "Build Watch", "Idle",
               "Waiting for changes", CSTATE_IDLE, 0, 0,
               {0}, 8.0f, 4.9f};

  targetIdx = 0;
  hubIdx = 0;
  rot = 0.0f;
  rotTarget = 0.0f;
}

static __attribute__((noinline)) void buildBackgroundCache() {
  const size_t pxCount = (size_t)SCREEN_WIDTH * SCREEN_HEIGHT;
  bgCache = (uint16_t *)ps_malloc(pxCount * sizeof(uint16_t));
  if (!bgCache) return;

  // Pre-render warm radial gradient (#2b1d15 -> #15100c -> #0b0907) using integer math
  const int rs = RS;
  const int midR = (rs * 55) / 100;
  for (int y = 0; y < SCREEN_HEIGHT; y++) {
    int dy = y - CY;
    for (int x = 0; x < SCREEN_WIDTH; x++) {
      int dx = x - CX;
      int dist = (int)sqrtf((float)(dx * dx + dy * dy));
      if (dist > rs) dist = rs;
      uint8_t r, g, b;
      if (dist < midR) {
        r = (uint8_t)(0x2B + ((0x15 - 0x2B) * dist) / midR);
        g = (uint8_t)(0x1D + ((0x10 - 0x1D) * dist) / midR);
        b = (uint8_t)(0x15 + ((0x0C - 0x15) * dist) / midR);
      } else {
        int spanR = rs - midR;
        int d2 = dist - midR;
        r = (uint8_t)(0x15 + ((0x0B - 0x15) * d2) / spanR);
        g = (uint8_t)(0x10 + ((0x09 - 0x10) * d2) / spanR);
        b = (uint8_t)(0x0C + ((0x07 - 0x0C) * d2) / spanR);
      }
      bgCache[y * SCREEN_WIDTH + x] = rgb888To565(r, g, b);
    }
  }

  // Bake the 3 subtle dashed concentric orbit rings into the background cache
  const float ringFracs[3] = {0.20f, 0.44f, 0.78f};
  for (int k = 0; k < 3; k++) {
    float r = ringFracs[k] * (float)RS;
    int steps = (int)(C_TAU * r / 6.0f);
    uint16_t ringCol = blend565(CPAL_INK, 0x15100C, 0.08f + k * 0.03f);
    for (int s = 0; s < steps; s++) {
      float a = ((float)s / (float)steps) * C_TAU;
      int px = CX + (int)lroundf(cosf(a) * r);
      int py = CY + (int)lroundf(sinf(a) * r);
      if (px >= 0 && px < SCREEN_WIDTH && py >= 0 && py < SCREEN_HEIGHT) {
        bgCache[py * SCREEN_WIDTH + px] = ringCol;
      }
    }
  }

  // Bake 60 watch/clock perimeter minute & hour ticks into the background cache
  uint16_t minTickCol = blend565(CPAL_INK, 0x0B0907, 0.22f);
  uint16_t hrTickCol  = blend565(CPAL_INK, 0x0B0907, 0.52f);
  for (int m = 0; m < 60; m++) {
    float a = ((float)m / 60.0f) * C_TAU;
    float ca = cosf(a), sa = sinf(a);
    bool isHour = (m % 5 == 0);
    int r0 = isHour ? (RS - 11) : (RS - 6);
    int r1 = RS - 1;
    uint16_t col = isHour ? hrTickCol : minTickCol;
    for (int r = r0; r <= r1; r++) {
      int px = CX + (int)lroundf(ca * (float)r);
      int py = CY + (int)lroundf(sa * (float)r);
      if (px >= 0 && px < SCREEN_WIDTH && py >= 0 && py < SCREEN_HEIGHT) {
        bgCache[py * SCREEN_WIDTH + px] = col;
      }
    }
  }
}

static void bakeCurvedTopHeader(const char *txt) {
  if (!bgCache || !txt || !txt[0]) return;
  const size_t pxCount = (size_t)SCREEN_WIDTH * SCREEN_HEIGHT;
  memcpy(canvas.getBuffer(), bgCache, pxCount * sizeof(uint16_t));

  LGFX_Sprite glyph(&canvas);
  glyph.setColorDepth(lgfx::rgb565_nonswapped);
  glyph.createSprite(20, 20);
  glyph.setFont(&fonts::Font2);
  glyph.setTextDatum(MC_DATUM);

  const uint16_t transp = rgb888To565(0x00, 0x00, 0x00);
  const uint16_t inkCol = blend565(CPAL_INK, 0x15100C, 0.45f);
  int len = (int)strlen(txt);
  const float stepDeg = 5.4f;
  const float startDeg = -((float)(len - 1) * stepDeg) * 0.5f;
  const float radius = 154.0f;

  for (int i = 0; i < len; i++) {
    float deg = startDeg + (float)i * stepDeg;
    float rad = (deg - 90.0f) * (3.14159265f / 180.0f);
    float gx = (float)CX + cosf(rad) * radius;
    float gy = (float)CY + sinf(rad) * radius;

    glyph.fillSprite(transp);
    glyph.setTextColor(inkCol, transp);
    char ch[2] = {txt[i], '\0'};
    glyph.drawString(ch, 10, 10);
    glyph.pushRotateZoom(&canvas, gx, gy, deg, 0.85f, 0.85f, transp);
  }
  glyph.deleteSprite();
  memcpy(bgCache, canvas.getBuffer(), pxCount * sizeof(uint16_t));
}

void constellation_init() {
  if (inited) return;
  inited = true;

  canvas.setPsram(true);
  canvas.setColorDepth(lgfx::rgb565_nonswapped);
  canvas.createSprite(SCREEN_WIDTH, SCREEN_HEIGHT);

  buildBackgroundCache();
  bakeCurvedTopHeader("AGENTS");
  seedMockupAgents();

  imgDsc.header.always_zero = 0;
  imgDsc.header.w = SCREEN_WIDTH;
  imgDsc.header.h = SCREEN_HEIGHT;
  imgDsc.header.cf = LV_IMG_CF_TRUE_COLOR;
  imgDsc.data_size = SCREEN_WIDTH * SCREEN_HEIGHT * 2;
  imgDsc.data = (const uint8_t *)canvas.getBuffer();

  constellation_render(millis());
}

lv_img_dsc_t *constellation_get_img_dsc() {
  return inited ? &imgDsc : nullptr;
}

void constellation_turn(int delta) {
  if (agentCount <= 0 || delta == 0) return;
  int step = (delta > 0) ? 1 : -1;
  targetIdx = (targetIdx + step + agentCount) % agentCount;
  rotTarget = focusRotFor(targetIdx);
}

void constellation_click_flash() {
  if (agentCount <= 0) return;
  flashActive = true;
  flashStartMs = millis();
  flashColor = stateColor(agents[hubIdx].state);
}

const ConstellationAgent *constellation_get_focused() {
  if (agentCount <= 0) return nullptr;
  return &agents[hubIdx];
}

int constellation_get_focused_index() {
  return targetIdx;
}

int constellation_get_count() {
  return agentCount;
}

const ConstellationAgent *constellation_get_by_platform(const char *platform) {
  for (int i = 0; i < agentCount; i++) {
    if (agents[i].platform == platform) return &agents[i];
  }
  return nullptr;
}

void constellation_set_live_agents(const ConstellationAgent *list, int count) {
  if (count <= 0) return;
  hasLiveFeed = true;
  int n = min(count, MAX_CONSTELLATION_AGENTS);
  for (int i = 0; i < n; i++) {
    float prevSpoke = (i < agentCount) ? agents[i].spokeLen : 12.0f;
    agents[i] = list[i];
    agents[i].spokeLen = prevSpoke;
    agents[i].pulseOffset = i * 1.4f;
  }
  agentCount = n;
  targetIdx = targetIdx % agentCount;
  hubIdx = hubIdx % agentCount;
  rotTarget = focusRotFor(targetIdx);
}

void constellation_upsert_single(const String &sessionId, const String &platform,
                                 ConstellationState state, const String &title, const String &detail) {
  // Replace seeded mockups on first real live session
  if (!hasLiveFeed) {
    hasLiveFeed = true;
    agentCount = 0;
  }

  String key = sessionId.length() ? sessionId : platform;
  int idx = -1;
  for (int i = 0; i < agentCount; i++) {
    if (agents[i].id == key) {
      idx = i;
      break;
    }
  }
  if (idx < 0) {
    if (agentCount < MAX_CONSTELLATION_AGENTS) {
      idx = agentCount++;
    } else {
      // Evict oldest idle slot or slot 0
      idx = 0;
      for (int i = 0; i < agentCount; i++) {
        if (agents[i].state == CSTATE_IDLE) { idx = i; break; }
      }
    }
    agents[idx].id = key;
    agents[idx].platform = platform;
    agents[idx].spokeLen = 12.0f;
    agents[idx].pulseOffset = idx * 1.3f;
    agents[idx].turnCount = 0;
    agents[idx].liveFeed = "";
  }

  ConstellationState prevState = agents[idx].state;
  String dispName = title;
  if (!dispName.length()) {
    if (platform == "antigravity") dispName = "Antigravity";
    else if (platform == "claude-code") dispName = "Claude Code";
    else dispName = platform;
  }
  agents[idx].name = dispName;

  String entry = detail.length() ? detail : title;
  agents[idx].nextText = entry;
  agents[idx].state = state;

  // Prepend newest live action into the rolling colored text ticker
  if (entry.length() > 0) {
    if (agents[idx].liveFeed.length() == 0 ||
        agents[idx].liveFeed.startsWith("Session ready") ||
        agents[idx].liveFeed.startsWith("Hooks armed")) {
      agents[idx].liveFeed = entry;
    } else if (!agents[idx].liveFeed.startsWith(entry)) {
      String combined = entry + "   ·   " + agents[idx].liveFeed;
      if (combined.length() > 140) combined = combined.substring(0, 140);
      agents[idx].liveFeed = combined;
    }
  }

  // Record a finished turn in morse history when transitioning working -> done/question
  if (prevState == CSTATE_WORKING && (state == CSTATE_DONE || state == CSTATE_QUESTION)) {
    uint16_t dur = max((uint16_t)5, agents[idx].elapsedSec);
    if (agents[idx].turnCount < MAX_AGENT_TURNS) {
      agents[idx].turns[agents[idx].turnCount++] = dur;
    } else {
      memmove(&agents[idx].turns[0], &agents[idx].turns[1], (MAX_AGENT_TURNS - 1) * sizeof(uint16_t));
      agents[idx].turns[MAX_AGENT_TURNS - 1] = dur;
    }
    agents[idx].elapsedSec = 0;
  }

  // Auto-focus ready agents at 3 o'clock (question or done)
  if (state == CSTATE_QUESTION || state == CSTATE_DONE) {
    targetIdx = idx;
    rotTarget = focusRotFor(targetIdx);
  }
}

static void drawNode(const ConstellationAgent &a, int x, int y, uint32_t col, float tSec, bool focused) {
  const int r = focused ? 10 : 8;

  if (a.state == CSTATE_WORKING) {
    float p = fmodf(tSec * 0.55f, 1.0f);
    int rRip = r + (int)(p * 18.0f);
    canvas.drawCircle(x, y, rRip, blend565(col, 0x15100C, (1.0f - p) * 0.55f));
    int rBreath = r + 5 + (int)(2.0f * sinf(tSec * 2.4f));
    canvas.drawCircle(x, y, rBreath, blend565(col, 0x15100C, 0.85f));
  } else if (a.state == CSTATE_QUESTION) {
    float b = 0.5f + 0.5f * sinf(tSec * 3.0f);
    canvas.fillCircle(x, y, r + 4 + (int)(b * 7.0f), blend565(col, 0x15100C, 0.25f + b * 0.2f));
  } else if (a.state == CSTATE_DONE) {
    float b = 0.5f + 0.5f * sinf(tSec * 2.0f);
    canvas.fillCircle(x, y, r + 4 + (int)(b * 4.0f), blend565(col, 0x15100C, 0.22f + b * 0.16f));
  }

  if (a.state == CSTATE_IDLE) {
    canvas.drawCircle(x, y, r, blend565(col, 0x15100C, 0.9f));
    canvas.drawCircle(x, y, r - 1, blend565(col, 0x15100C, 0.9f));
  } else {
    canvas.fillSmoothCircle(x, y, r, rgb888To565((col >> 16) & 0xFF, (col >> 8) & 0xFF, col & 0xFF));
  }

  if (a.state == CSTATE_QUESTION) {
    canvas.setTextDatum(lgfx::middle_center);
    canvas.setTextColor(rgb888To565(0x12, 0x0E, 0x0B));
    canvas.setTextSize(1);
    canvas.drawString("?", x, y + 1);
  } else if (a.state == CSTATE_DONE) {
    uint16_t dk = rgb888To565(0x12, 0x0E, 0x0B);
    canvas.drawWideLine(x - 4, y, x - 1, y + 3, 2, dk);
    canvas.drawWideLine(x - 1, y + 3, x + 4, y - 3, 2, dk);
  }
}

static void drawMorseTurns(const ConstellationAgent &a, float ang, uint32_t col, float tSec, bool focused) {
  float ca = cosf(ang), sa = sinf(ang);
  float px = -sa, py = ca;  // perpendicular vector (below radius line)
  float rowOffset = focused ? 26.0f : 12.0f;
  float xCursor = (float)(RS - 32);
  const float xMin = 42.0f;

  // Live pulsing dot for working agent
  if (a.state == CSTATE_WORKING) {
    float pulse = 0.55f + 0.45f * sinf(tSec * 4.0f);
    uint16_t c = blend565(col, 0x15100C, pulse);
    float bx = CX + ca * xCursor + px * rowOffset;
    float by = CY + sa * xCursor + py * rowOffset;
    canvas.fillCircle((int)bx, (int)by, 2, c);
    xCursor -= 8.0f;
  }

  for (int i = a.turnCount - 1; i >= 0; i--) {
    float len = fmaxf(4.0f, fminf(24.0f, 3.0f + 5.0f * log2f(1.0f + (float)a.turns[i] / 12.0f)));
    if (xCursor - len < xMin) {
      xCursor = (float)(RS - 32);
      rowOffset += 6.0f;
      if (rowOffset > (focused ? 44.0f : 26.0f)) break;
    }
    float alpha = fmaxf(0.22f, 0.72f - (float)(a.turnCount - 1 - i) * 0.05f);
    uint16_t c = blend565(col, 0x15100C, alpha);
    float x1 = CX + ca * xCursor + px * rowOffset;
    float y1 = CY + sa * xCursor + py * rowOffset;
    float x0 = CX + ca * (xCursor - len) + px * rowOffset;
    float y0 = CY + sa * (xCursor - len) + py * rowOffset;
    canvas.drawWideLine(x0, y0, x1, y1, 2.2f, c);
    xCursor -= (len + 4.0f);
  }
}

static void drawEdgeGlow(float ang, float sp, uint32_t col, bool focused, float tSec, ConstellationState st) {
  float k = (st == CSTATE_IDLE) ? 0.18f :
            (st == CSTATE_WORKING) ? (0.55f + 0.18f * sinf(tSec * 2.2f)) :
            (st == CSTATE_QUESTION) ? (0.78f + 0.22f * sinf(tSec * 3.0f)) : 0.72f;
  if (focused) k = fminf(1.0f, k * 1.45f);

  float degCenter = ang * 57.29578f;
  float halfDeg = fminf(46.0f, (sp * 57.29578f) * 0.42f);
  float a0 = degCenter - halfDeg;
  float a1 = degCenter + halfDeg;

  // 4 layered concentric edge glow arcs fading inward from the glass rim
  const int radii[4] = {RS, RS - 6, RS - 13, RS - 21};
  const int widths[4] = {6, 7, 8, 8};
  const float alphas[4] = {0.65f, 0.42f, 0.22f, 0.10f};
  for (int layer = 0; layer < 4; layer++) {
    uint16_t c = blend565(col, 0x0B0907, alphas[layer] * k);
    canvas.fillArc(CX, CY, radii[layer], radii[layer] - widths[layer], a0, a1, c);
  }
}

static void drawSpokeTag(const ConstellationAgent &a, float ang, uint32_t col, bool focused) {
  const float tagR = 102.0f;
  int tx = CX + (int)lroundf(cosf(ang) * tagR);
  int ty = CY + (int)lroundf(sinf(ang) * tagR);

  // Skip tags that would overlap the bottom focused card or top MEDIA/dual pills
  if (ty > 196 && abs(tx - CX) < 118) return;
  if (ty < 126 && abs(tx - CX) < 105) return;

  String tag = a.name;
  if (tag.length() > 7) tag = tag.substring(0, 7);
  const char *stGlyph = (a.state == CSTATE_QUESTION) ? " ?" :
                        (a.state == CSTATE_DONE)     ? " OK" :
                        (a.state == CSTATE_WORKING)  ? " *" : "";
  tag += stGlyph;

  int pillW = (int)tag.length() * 6 + 12;
  int pillH = 18;
  uint16_t bgCol = focused ? blend565(col, 0x15100C, 0.28f) : rgb888To565(0x19, 0x13, 0x0F);
  uint16_t bdCol = blend565(col, 0x15100C, focused ? 0.9f : 0.45f);
  canvas.fillRoundRect(tx - pillW / 2, ty - pillH / 2, pillW, pillH, 9, bgCol);
  canvas.drawRoundRect(tx - pillW / 2, ty - pillH / 2, pillW, pillH, 9, bdCol);

  canvas.setTextDatum(lgfx::middle_center);
  canvas.setFont(&fonts::Font0);
  canvas.setTextSize(1);
  canvas.setTextColor(focused ? rgb888To565(0xFF, 0xFF, 0xFF)
                              : rgb888To565((col >> 16) & 0xFF, (col >> 8) & 0xFF, col & 0xFF));
  canvas.drawString(tag.c_str(), tx, ty + 1);
}

void constellation_render(uint32_t nowMs) {
  if (!inited || !canvas.getBuffer()) return;

  // Smoothly interpolate ring rotation toward target along shortest path
  float d = atan2f(sinf(rotTarget - rot), cosf(rotTarget - rot));
  rot += d * 0.16f;
  if (fabsf(d) < 0.002f) rot = rotTarget;

  // Copy pre-rendered warm obsidian radial backdrop + dashed rings + 60 clock ticks
  if (bgCache) {
    memcpy(canvas.getBuffer(), bgCache, SCREEN_WIDTH * SCREEN_HEIGHT * sizeof(uint16_t));
  } else {
    canvas.fillScreen(rgb888To565(0x15, 0x10, 0x0C));
  }

  if (agentCount <= 0) return;

  // Determine which agent is currently at 3 o'clock (0 rad)
  float sp = spanAngle();
  hubIdx = (((int)lroundf(-rot / sp) % agentCount) + agentCount) % agentCount;

  const float hubR = (float)RS * 0.21f;       // ~37px
  const float maxSpoke = hubR - 4.0f;         // ~33px
  const float nodeR = (float)(RS - 22);       // ~154px
  const float tNow = (float)nowMs / 1000.0f;

  // 0. Edge glow from each agent's side + clock-sector divider lines
  uint16_t divCol = blend565(CPAL_INK, 0x15100C, 0.10f);
  for (int i = 0; i < agentCount; i++) {
    float ang = agentAngle(i);
    uint32_t col = stateColor(agents[i].state);
    drawEdgeGlow(ang, sp, col, (i == hubIdx), tNow + agents[i].pulseOffset, agents[i].state);

    if (agentCount > 1) {
      float divAng = ang + sp * 0.5f;
      float cd = cosf(divAng), sd = sinf(divAng);
      canvas.drawLine(CX + (int)(cd * (hubR + 4)), CY + (int)(sd * (hubR + 4)),
                      CX + (int)(cd * (RS - 26)), CY + (int)(sd * (RS - 26)), divCol);
    }
  }

  // Fixed 3 o'clock bezel index marker (watch triangle)
  uint16_t ptrCol = rgb888To565(0xF4, 0xED, 0xE4);
  canvas.fillTriangle(CX + RS - 2, CY, CX + RS - 10, CY - 5, CX + RS - 10, CY + 5, ptrCol);

  // 1. Center clock hub: rotating ticks + colored readiness hands + center watch pin
  canvas.drawCircle(CX, CY, (int)hubR, blend565(CPAL_INK, 0x2B1D15, 0.20f));
  for (int i = 0; i < agentCount; i++) {
    float ang = agentAngle(i);
    float ca = cosf(ang), sa = sinf(ang);
    uint32_t col = stateColor(agents[i].state);

    // Hub tick
    uint16_t tickCol = (i == hubIdx)
                           ? blend565(CPAL_INK, 0x2B1D15, 0.95f)
                           : blend565(CPAL_INK, 0x2B1D15, 0.35f);
    canvas.drawLine(CX + (int)(ca * (hubR - 7)), CY + (int)(sa * (hubR - 7)),
                    CX + (int)(ca * hubR), CY + (int)(sa * hubR), tickCol);

    // Readiness clock hand (colored by each process's live state!)
    float targetLen = maxSpoke * stateReady(agents[i].state);
    agents[i].spokeLen += (targetLen - agents[i].spokeLen) * 0.16f;
    uint16_t handCol = rgb888To565((col >> 16) & 0xFF, (col >> 8) & 0xFF, col & 0xFF);
    canvas.drawWideLine(CX + ca * 4.0f, CY + sa * 4.0f,
                        CX + ca * agents[i].spokeLen, CY + sa * agents[i].spokeLen,
                        (i == hubIdx) ? 4.5f : 3.2f, handCol);
  }
  // Center watch pinion cap
  canvas.fillSmoothCircle(CX, CY, 5, rgb888To565(0xF4, 0xED, 0xE4));
  canvas.fillCircle(CX, CY, 2, rgb888To565(0x15, 0x10, 0x0C));

  // 2. Outer agent nodes + per-spoke status tags
  for (int i = 0; i < agentCount; i++) {
    float ang = agentAngle(i);
    int nx = CX + (int)lroundf(cosf(ang) * nodeR);
    int ny = CY + (int)lroundf(sinf(ang) * nodeR);
    uint32_t col = stateColor(agents[i].state);
    bool focused = (i == hubIdx);

    drawNode(agents[i], nx, ny, col, tNow + agents[i].pulseOffset, focused);
    drawSpokeTag(agents[i], ang, col, focused);
  }

  // 3. Click flash halo on the 3 o'clock focused node (crisp Montserrat text is rendered by LVGL overlay)
  if (flashActive) {
    float p = (float)(nowMs - flashStartMs) / (float)FLASH_MS;
    if (p >= 1.0f) {
      flashActive = false;
    } else {
      float env = sinf(3.1415926f * p);
      float ang = agentAngle(hubIdx);
      int fx = CX + (int)lroundf(cosf(ang) * nodeR);
      int fy = CY + (int)lroundf(sinf(ang) * nodeR);
      uint16_t hc = blend565(flashColor, 0x15100C, 0.75f * env);
      canvas.drawCircle(fx, fy, 12 + (int)(26.0f * p), hc);
      canvas.drawCircle(fx, fy, 13 + (int)(26.0f * p), hc);
    }
  }
}

void constellation_get_led_color(int ledIdx, int ledCount, uint8_t &r, uint8_t &g, uint8_t &b) {
  r = 6; g = 4; b = 3;
  if (agentCount <= 0 || ledCount <= 0) return;

  float ledAng = ((float)ledIdx / (float)ledCount) * C_TAU;
  float bestW = 0.0f;
  uint32_t bestCol = CPAL_IDLE;

  for (int i = 0; i < agentCount; i++) {
    float ang = agentAngle(i);
    float diff = fabsf(atan2f(sinf(ledAng - ang), cosf(ledAng - ang)));
    float w = fmaxf(0.0f, 1.0f - diff / (C_TAU / (float)agentCount * 0.75f));
    if (i == hubIdx) w *= 1.45f;
    if (w > bestW) {
      bestW = w;
      bestCol = stateColor(agents[i].state);
    }
  }

  float scale = fminf(0.24f, bestW * 0.16f);
  r = (uint8_t)(((bestCol >> 16) & 0xFF) * scale);
  g = (uint8_t)(((bestCol >> 8) & 0xFF) * scale);
  b = (uint8_t)((bestCol & 0xFF) * scale);
}
