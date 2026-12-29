#pragma once
/* 위험 판정 로직.
 *
 * 하드웨어 코드(DW3000, WiFi, 릴레이)와 분리해서 PC에서도 테스트할 수 있다.
 *   g++ -std=c++17 tests/safety_logic_test.cpp -o safety_test && ./safety_test
 *
 * 원칙: 위험 진입은 빠르게, 해제는 신중하게. 모르면 위험으로 본다. */

#include <stdint.h>

#define ENTER_DISTANCE_M   3.00
#define EXIT_DISTANCE_M    3.20
#define CONFIRM_OFF_COUNT  3      /* 안전 거리가 연속 몇 번 확인되어야 해제하는가 */
#define LINK_LOST_COUNT    20     /* 위험 중 신호가 몇 번 끊기면 "통신 이상"으로 보는가 */

/* 안테나 보정 전에는 오차가 ±10~30cm라, 바로 앞에 있으면 거리가 음수로 나올 수 있다.
 * 이 범위의 음수는 "신호 없음"이 아니라 0m로 본다. */
#define NEGATIVE_TOLERANCE_M 0.50
#define MAX_VALID_DISTANCE_M 30.0

#define DIST_FILTER_SIZE    5
#define ENTER_FILTER_SIZE   3

/* 응답 없는 태그는 5번에 1번만 호출해 다른 태그의 측정 주기를 줄인다 */
#define SLOW_POLL_THRESHOLD 10
#define SLOW_POLL_PERIOD     5

struct TagState {
  uint8_t id;
  bool    inDanger;
  bool    linkLost;       /* 위험 상태에서 신호가 끊김. 경고는 유지한다 */
  int     outsideCount;
  int     noRangeCount;
  double  distBuf[DIST_FILTER_SIZE];
  int     distIdx;
  int     distCount;
  double  lastFiltered;
  int     absentCount;
  uint8_t pollSkip;
};

enum SafetyEvent {
  EVENT_NONE,
  EVENT_DANGER_ENTER,
  EVENT_SAFE_EXIT,
  EVENT_LINK_LOST,
  EVENT_SLOW_POLL
};

static inline TagState makeTagState(uint8_t id)
{
  TagState t = {};
  t.id = id;
  return t;
}

/* 쓸 수 있는 거리면 true. 작은 음수는 0m로 바꾼다. */
static inline bool normalizeDistance(double raw, double *out)
{
  if (raw < -NEGATIVE_TOLERANCE_M || raw > MAX_VALID_DISTANCE_M) return false;
  *out = raw < 0.0 ? 0.0 : raw;
  return true;
}

static inline void pushSample(TagState &t, double raw)
{
  t.distBuf[t.distIdx] = raw;
  t.distIdx = (t.distIdx + 1) % DIST_FILTER_SIZE;
  if (t.distCount < DIST_FILTER_SIZE) t.distCount++;
}

static inline double medianOfLast(const TagState &t, int n)
{
  if (n > t.distCount) n = t.distCount;
  if (n <= 0) return -1.0;

  double tmp[DIST_FILTER_SIZE];
  for (int k = 0; k < n; k++) {
    int idx = (t.distIdx - 1 - k + DIST_FILTER_SIZE * 2) % DIST_FILTER_SIZE;
    tmp[k]  = t.distBuf[idx];
  }
  for (int i = 1; i < n; i++) {
    double key = tmp[i];
    int j = i - 1;
    while (j >= 0 && tmp[j] > key) { tmp[j + 1] = tmp[j]; j--; }
    tmp[j + 1] = key;
  }
  return tmp[n / 2];
}

/* 유효한 거리를 받았을 때 */
static inline SafetyEvent onDistance(TagState &t, double dist)
{
  t.noRangeCount = 0;
  t.absentCount  = 0;
  t.pollSkip     = 0;
  t.linkLost     = false;
  pushSample(t, dist);

  double enterDist = medianOfLast(t, ENTER_FILTER_SIZE);
  double exitDist  = medianOfLast(t, DIST_FILTER_SIZE);
  t.lastFiltered   = exitDist;

  if (!t.inDanger) {
    if (enterDist <= ENTER_DISTANCE_M) {
      t.inDanger     = true;
      t.outsideCount = 0;
      return EVENT_DANGER_ENTER;
    }
    return EVENT_NONE;
  }

  if (exitDist < EXIT_DISTANCE_M) {
    t.outsideCount = 0;
    return EVENT_NONE;
  }
  if (++t.outsideCount < CONFIRM_OFF_COUNT) return EVENT_NONE;

  t.inDanger     = false;
  t.outsideCount = 0;
  return EVENT_SAFE_EXIT;
}

/* 응답이 없거나 쓸 수 없는 값일 때.
 * 위험 중이면 경고를 끄지 않는다. 작업자가 장비나 철판에 가려도 신호는 끊기기 때문에,
 * 실제로 멀어진 거리를 확인해야만 해제한다. */
static inline SafetyEvent onNoRange(TagState &t)
{
  if (t.inDanger) {
    if (t.linkLost) return EVENT_NONE;
    if (++t.noRangeCount < LINK_LOST_COUNT) return EVENT_NONE;
    t.linkLost = true;
    return EVENT_LINK_LOST;
  }

  t.absentCount++;
  if (t.absentCount < SLOW_POLL_THRESHOLD) return EVENT_NONE;
  t.pollSkip = SLOW_POLL_PERIOD - 1;
  return t.absentCount == SLOW_POLL_THRESHOLD ? EVENT_SLOW_POLL : EVENT_NONE;
}
