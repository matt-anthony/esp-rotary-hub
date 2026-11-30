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

static uint32_t stateColor(ConstellationState s) {
  switch (s) {
    case CSTATE_WORKING:  return CPAL_WORKING;
    case CSTATE_QUESTION: return CPAL_QUESTION;
    case CSTATE_DONE:     return CPAL_DONE;
    default:              return CPAL_IDLE;
  }
}

static float stateReady(ConstellationState s) {
  switch (s) {
    case CSTATE_QUESTION: return 1.0f;
    case CSTATE_DONE:     return 0.80f;
    case CSTATE_WORKING:  return 0.55f;
    default:              return 0.25f;
  }
}

static const char *stateLabel(ConstellationState s) {
  switch (s) {
    case CSTATE_WORKING:  return "WORKING";
    case CSTATE_QUESTION: return "NEEDS ANSWER";
    case CSTATE_DONE:     return "DONE - READ ME";
    default:              return "NOT ACTIVE";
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
  agentCount = 4;
  hasLiveFeed = false;

  agents[0] = {"sim-0", "antigravity", "Antigravity", "Keep legacy API?", CSTATE_QUESTION, 42, 7,
               {18, 45, 12, 95, 30, 62, 14}, 28.0f, 0.4f};
  agents[1] = {"sim-1", "claude-code", "Claude Code", "Writing unit tests", CSTATE_WORKING, 19, 9,
               {10, 22, 65, 15, 48, 34, 80, 12, 26}, 18.0f, 1.9f};
  agents[2] = {"sim-2", "antigravity", "Auth Refactor", "Ready to review", CSTATE_DONE, 128, 6,
               {32, 88, 25, 140, 44, 19}, 24.0f, 3.5f};
  agents[3] = {"sim-3", "vscode", "Docs Index", "Idle session", CSTATE_IDLE, 0, 4,
               {14, 28, 11, 52}, 8.0f, 5.1f};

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
}

void constellation_init() {
  if (inited) return;
  inited = true;

  canvas.setPsram(true);
  canvas.setColorDepth(lgfx::rgb565_nonswapped);
  canvas.createSprite(SCREEN_WIDTH, SCREEN_HEIGHT);

  buildBackgroundCache();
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

void constellation_upsert_single(const String &platform, ConstellationState state,
                                 const String &title, const String &detail) {
  // Replace mockup agents on first real hook event
  if (!hasLiveFeed) {
    hasLiveFeed = true;
    agentCount = 0;
  }

  int idx = -1;
  for (int i = 0; i < agentCount; i++) {
    if (agents[i].platform == platform) {
      idx = i;
      break;
    }
  }
  if (idx < 0) {
    if (agentCount < MAX_CONSTELLATION_AGENTS) {
      idx = agentCount++;
      agents[idx].id = platform;
      agents[idx].platform = platform;
      agents[idx].spokeLen = 12.0f;
      agents[idx].pulseOffset = idx * 1.5f;
      agents[idx].turnCount = 0;
    } else {
      idx = 0;
    }
  }

  ConstellationState prevState = agents[idx].state;
  agents[idx].name = title.length() ? title : platform;
  agents[idx].nextText = detail;
  agents[idx].state = state;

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

void constellation_render(uint32_t nowMs) {
  if (!inited || !canvas.getBuffer()) return;

  // Smoothly interpolate ring rotation toward target along shortest path
  float d = atan2f(sinf(rotTarget - rot), cosf(rotTarget - rot));
  rot += d * 0.16f;
  if (fabsf(d) < 0.002f) rot = rotTarget;

  // Copy pre-rendered warm obsidian radial backdrop + dashed rings
  if (bgCache) {
    memcpy(canvas.getBuffer(), bgCache, SCREEN_WIDTH * SCREEN_HEIGHT * sizeof(uint16_t));
  } else {
    canvas.fillScreen(rgb888To565(0x15, 0x10, 0x0C));
  }

  if (agentCount <= 0) return;

  // Determine which agent is currently at 3 o'clock (0 rad)
  float sp = spanAngle();
  hubIdx = (((int)lroundf(-rot / sp) % agentCount) + agentCount) % agentCount;

  const float hubR = (float)RS * 0.20f;       // ~35px
  const float maxSpoke = hubR - 5.0f;         // ~30px
  const float nodeR = (float)(RS - 18);       // ~158px
  const float tNow = (float)nowMs / 1000.0f;

  // 1. Center hub ticks + terracotta readiness spokes
  uint16_t spokeCol = rgb888To565(0xD9, 0x77, 0x57);
  for (int i = 0; i < agentCount; i++) {
    float ang = agentAngle(i);
    float ca = cosf(ang), sa = sinf(ang);

    // Hub tick
    uint16_t tickCol = (i == hubIdx)
                           ? blend565(CPAL_INK, 0x2B1D15, 0.92f)
                           : blend565(CPAL_INK, 0x2B1D15, 0.35f);
    canvas.drawLine(CX + (int)(ca * (hubR - 6)), CY + (int)(sa * (hubR - 6)),
                    CX + (int)(ca * hubR), CY + (int)(sa * hubR), tickCol);

    // Readiness spoke
    float targetLen = maxSpoke * stateReady(agents[i].state);
    agents[i].spokeLen += (targetLen - agents[i].spokeLen) * 0.15f;
    canvas.drawWideLine(CX + ca * 5.0f, CY + sa * 5.0f,
                        CX + ca * agents[i].spokeLen, CY + sa * agents[i].spokeLen,
                        4.0f, spokeCol);
  }

  // 2. Outer agent nodes + morse-code turn history
  for (int i = 0; i < agentCount; i++) {
    float ang = agentAngle(i);
    int nx = CX + (int)lroundf(cosf(ang) * nodeR);
    int ny = CY + (int)lroundf(sinf(ang) * nodeR);
    uint32_t col = stateColor(agents[i].state);
    bool focused = (i == hubIdx);

    drawMorseTurns(agents[i], ang, col, tNow + agents[i].pulseOffset, focused);
    drawNode(agents[i], nx, ny, col, tNow + agents[i].pulseOffset, focused);
  }

  // 3. Focused 3 o'clock agent horizontal label stack (crisp, zero overlap)
  const ConstellationAgent &fa = agents[hubIdx];
  uint32_t fCol = stateColor(fa.state);
  int tx = CX + (int)hubR + 6;  // ~221px (runs cleanly to ~334px right of hub)

  canvas.setTextDatum(lgfx::middle_left);
  canvas.setFont(&fonts::Font2);
  canvas.setTextSize(1);

  // Truncate name cleanly to fit 114px
  String nm = fa.name;
  if (nm.length() > 14) nm = nm.substring(0, 13) + "~";
  canvas.setTextColor(rgb888To565(0xFF, 0xFF, 0xFF));
  canvas.drawString(nm.c_str(), tx, CY - 10);

  // Status line in state color
  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(rgb888To565((fCol >> 16) & 0xFF, (fCol >> 8) & 0xFF, fCol & 0xFF));
  canvas.drawString(stateLabel(fa.state), tx, CY + 4);

  // Action hint (for question / done / working)
  if (fa.nextText.length() > 0) {
    String hint = fa.nextText;
    if (hint.length() > 18) hint = hint.substring(0, 17) + "~";
    uint32_t hintCol = (fa.state == CSTATE_QUESTION) ? 0xF2D58A :
                       (fa.state == CSTATE_DONE)     ? 0xBFDDB4 : CPAL_DIM;
    canvas.setTextColor(rgb888To565((hintCol >> 16) & 0xFF, (hintCol >> 8) & 0xFF, hintCol & 0xFF));
    canvas.drawString(hint.c_str(), tx, CY + 16);
  }

  // 4. Subtle top/bottom labels inside safe circular area
  canvas.setTextDatum(lgfx::middle_center);
  canvas.setFont(&fonts::Font0);
  canvas.setTextColor(rgb888To565(0xA3, 0x96, 0x85));
  canvas.drawString("TURN DIAL  |  CLICK TO OPEN", CX, SCREEN_HEIGHT - 28);

  // 5. Click flash halo on the 3 o'clock focused node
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
