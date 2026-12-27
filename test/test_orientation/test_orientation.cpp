// Host tests for choosing the screen rotation from gravity: pio test -e native
#include <unity.h>

#include "../../src/orientation/orientation.h"

namespace {

constexpr float UPRIGHT = 1.0f;
constexpr float UPSIDE_DOWN = -1.0f;
constexpr uint32_t SAMPLE_MS = 100;

// Feeds the same sample every 100 ms from `from` up to and including `to`. Returns true when any sample changed the
// rotation.
bool hold(OrientationTracker &t, uint32_t from, uint32_t to, float vertical, float horizontal = 0.0f) {
  bool changed = false;
  for (uint32_t ms = from; ms - from <= to - from; ms += SAMPLE_MS) {
    changed = t.update(ms, vertical, horizontal) || changed;
  }
  return changed;
}

// A tracker that has seen the upright position.
OrientationTracker upright(uint32_t at = 0) {
  OrientationTracker t;
  t.update(at, UPRIGHT, 0.0f);
  return t;
}

}  // namespace

void test_starts_upright_before_any_position() {
  OrientationTracker t;
  TEST_ASSERT_FALSE(t.upsideDown());
}

void test_first_position_is_taken_at_once() {
  OrientationTracker t;
  TEST_ASSERT_TRUE(t.update(0, UPSIDE_DOWN, 0.0f));
  TEST_ASSERT_TRUE(t.upsideDown());

  OrientationTracker u;
  TEST_ASSERT_FALSE(u.update(0, UPRIGHT, 0.0f));  // already upright: no change
  TEST_ASSERT_FALSE(u.upsideDown());
}

void test_first_position_after_lying_flat_is_taken_at_once() {
  OrientationTracker t;
  hold(t, 0, 5000, 0.02f, 0.01f);
  TEST_ASSERT_FALSE(t.upsideDown());
  TEST_ASSERT_TRUE(t.update(5100, UPSIDE_DOWN, 0.0f));
  TEST_ASSERT_TRUE(t.upsideDown());
}

void test_turned_upside_down_after_hold_time() {
  OrientationTracker t = upright();
  TEST_ASSERT_FALSE(hold(t, 1000, 2000, UPSIDE_DOWN));  // 1 s
  TEST_ASSERT_FALSE(t.upsideDown());
  TEST_ASSERT_FALSE(hold(t, 2100, 2400, UPSIDE_DOWN));  // 1.4 s
  TEST_ASSERT_FALSE(t.upsideDown());
  TEST_ASSERT_TRUE(t.update(2500, UPSIDE_DOWN, 0.0f));  // 1.5 s
  TEST_ASSERT_TRUE(t.upsideDown());
}

void test_and_back_upright_after_hold_time() {
  OrientationTracker t;
  t.update(0, UPSIDE_DOWN, 0.0f);
  TEST_ASSERT_FALSE(hold(t, 100, 1500, UPRIGHT));
  TEST_ASSERT_TRUE(t.update(1600, UPRIGHT, 0.0f));
  TEST_ASSERT_FALSE(t.upsideDown());
}

void test_bump_shorter_than_hold_time_keeps_rotation() {
  OrientationTracker t = upright();
  hold(t, 1000, 2000, UPSIDE_DOWN);
  hold(t, 2100, 3000, UPRIGHT);
  TEST_ASSERT_FALSE(hold(t, 3100, 4000, UPSIDE_DOWN));  // the hold starts again
  TEST_ASSERT_FALSE(t.upsideDown());
}

void test_lying_flat_keeps_rotation_and_restarts_hold() {
  OrientationTracker t = upright();
  t.update(100, UPSIDE_DOWN, 0.0f);
  hold(t, 200, 10000, -0.05f, 0.02f);  // on its back
  TEST_ASSERT_FALSE(t.upsideDown());
  TEST_ASSERT_FALSE(hold(t, 10100, 11500, UPSIDE_DOWN));
  TEST_ASSERT_TRUE(t.update(11600, UPSIDE_DOWN, 0.0f));
}

void test_lying_flat_while_upside_down_keeps_180() {
  OrientationTracker t;
  t.update(0, UPSIDE_DOWN, 0.0f);
  TEST_ASSERT_FALSE(hold(t, 100, 60000, 0.02f, -0.03f));
  TEST_ASSERT_TRUE(t.upsideDown());
}

void test_long_edge_is_no_position() {
  OrientationTracker t = upright();
  TEST_ASSERT_FALSE(hold(t, 100, 5000, -0.6f, 0.8f));  // more gravity across than along the picture
  TEST_ASSERT_FALSE(t.upsideDown());
  OrientationTracker fresh;
  TEST_ASSERT_FALSE(hold(fresh, 0, 5000, -0.1f, 1.0f));
  TEST_ASSERT_FALSE(fresh.upsideDown());
}

void test_threshold() {
  OrientationTracker below;
  TEST_ASSERT_FALSE(below.update(0, -0.49f, 0.0f));
  TEST_ASSERT_FALSE(below.upsideDown());

  OrientationTracker at;
  TEST_ASSERT_TRUE(at.update(0, -0.5f, 0.0f));
  TEST_ASSERT_TRUE(at.upsideDown());

  // Tilted but still mostly along the picture's vertical axis.
  OrientationTracker tilted;
  TEST_ASSERT_TRUE(tilted.update(0, -0.7f, 0.69f));
}

void test_read_failure_restarts_hold() {
  OrientationTracker t = upright();
  hold(t, 100, 1200, UPSIDE_DOWN);
  t.readFailed();
  TEST_ASSERT_FALSE(hold(t, 1400, 2800, UPSIDE_DOWN));
  TEST_ASSERT_FALSE(t.upsideDown());
  TEST_ASSERT_TRUE(t.update(2900, UPSIDE_DOWN, 0.0f));
}

void test_hold_across_millis_wrap() {
  const uint32_t start = 0xFFFFFFFFu - 700;
  OrientationTracker t = upright(start - 100);
  TEST_ASSERT_FALSE(hold(t, start, start + 1400, UPSIDE_DOWN));
  TEST_ASSERT_TRUE(t.update(start + 1500, UPSIDE_DOWN, 0.0f));
}

// Scenario: back to following the sensor
void test_restart_takes_the_first_position_at_once() {
  OrientationTracker t = upright();
  t.restart(true);
  TEST_ASSERT_TRUE(t.upsideDown());
  TEST_ASSERT_TRUE(t.update(100, UPRIGHT, 0.0f));
  TEST_ASSERT_FALSE(t.upsideDown());
}

// Scenario: back to following the sensor while lying flat
void test_restart_while_flat_keeps_the_rotation_shown() {
  OrientationTracker t = upright();
  t.restart(true);
  TEST_ASSERT_FALSE(hold(t, 100, 5000, 0.02f, 0.01f));
  TEST_ASSERT_TRUE(t.upsideDown());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_starts_upright_before_any_position);
  RUN_TEST(test_first_position_is_taken_at_once);
  RUN_TEST(test_first_position_after_lying_flat_is_taken_at_once);
  RUN_TEST(test_turned_upside_down_after_hold_time);
  RUN_TEST(test_and_back_upright_after_hold_time);
  RUN_TEST(test_bump_shorter_than_hold_time_keeps_rotation);
  RUN_TEST(test_lying_flat_keeps_rotation_and_restarts_hold);
  RUN_TEST(test_lying_flat_while_upside_down_keeps_180);
  RUN_TEST(test_long_edge_is_no_position);
  RUN_TEST(test_threshold);
  RUN_TEST(test_read_failure_restarts_hold);
  RUN_TEST(test_hold_across_millis_wrap);
  RUN_TEST(test_restart_takes_the_first_position_at_once);
  RUN_TEST(test_restart_while_flat_keeps_the_rotation_shown);
  return UNITY_END();
}
