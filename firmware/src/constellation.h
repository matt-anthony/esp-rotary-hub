#pragma once

#include <Arduino.h>
#include <lvgl.h>

#define MAX_CONSTELLATION_AGENTS 8
#define MAX_AGENT_TURNS 16

enum ConstellationState : uint8_t {
  CSTATE_IDLE     = 0,
  CSTATE_WORKING  = 1,
  CSTATE_QUESTION = 2,
  CSTATE_DONE     = 3
};

struct ConstellationAgent {
  String id;
  String platform;
  String name;
  String nextText;
  String liveFeed;                  // Rolling live activity ticker text
  ConstellationState state;
  uint16_t elapsedSec;
  uint8_t turnCount;
  uint16_t turns[MAX_AGENT_TURNS];
  float spokeLen;                   // animated hub spoke length
  float pulseOffset;
};

void constellation_init();
lv_img_dsc_t *constellation_get_img_dsc();
void constellation_render(uint32_t nowMs);
void constellation_turn(int delta);
void constellation_click_flash();
const ConstellationAgent *constellation_get_focused();
int constellation_get_focused_index();
int constellation_get_count();
const ConstellationAgent *constellation_get_by_platform(const char *platform);
uint32_t constellation_state_color(ConstellationState s);
const char *constellation_state_label(ConstellationState s);
void constellation_set_live_agents(const ConstellationAgent *list, int count);
void constellation_upsert_single(const String &sessionId, const String &platform,
                                 ConstellationState state, const String &title, const String &detail);
void constellation_get_led_color(int ledIdx, int ledCount, uint8_t &r, uint8_t &g, uint8_t &b);
