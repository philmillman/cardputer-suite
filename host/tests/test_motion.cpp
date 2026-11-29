#include <cmath>

#include "motion/motion.h"
#include "test.h"

using motion::Reading;
using motion::Tracker;

namespace {

constexpr float kDt = 0.01f;  // the poll task's 100Hz

// Gravity as the accelerometer sees it with the board tilted `roll` degrees right edge
// down and `pitch` degrees top edge down.
Reading tilted(float roll, float pitch) {
  const float r = roll * 0.01745329f;
  const float p = pitch * 0.01745329f;
  Reading out;
  out.ax = -std::sin(r) * std::cos(p);
  out.ay = -std::sin(p);
  out.az = std::cos(r) * std::cos(p);
  return out;
}

void hold(Tracker& t, const Reading& r, float seconds) {
  for (float at = 0.0f; at < seconds; at += kDt) t.update(r, kDt);
}

bool near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance; }

}  // namespace

TEST(motion_flat_reads_zero) {
  Tracker t;
  hold(t, tilted(0, 0), 0.5f);
  CHECK(t.tiltX() == 0.0f);
  CHECK(t.tiltY() == 0.0f);
  CHECK(t.shake() == 0.0f);
  CHECK_EQ(t.shakes(), 0);
}

TEST(motion_tilt_signs_and_range) {
  Tracker t;
  hold(t, tilted(20, 0), 1.0f);
  CHECK(t.tiltX() > 0.3f && t.tiltX() < 0.6f);
  CHECK(t.tiltY() == 0.0f);
  hold(t, tilted(0, -20), 1.0f);
  CHECK(t.tiltX() == 0.0f);
  CHECK(t.tiltY() < -0.3f && t.tiltY() > -0.6f);
  // Past the range it stays at the end.
  hold(t, tilted(70, 0), 1.0f);
  CHECK(t.tiltX() == 1.0f);
  hold(t, tilted(-70, 0), 1.0f);
  CHECK(t.tiltX() == -1.0f);
}

TEST(motion_dead_zone) {
  CHECK(motion::tiltFromDegrees(Tracker::kDeadZoneDegrees * 0.9f) == 0.0f);
  CHECK(motion::tiltFromDegrees(-Tracker::kDeadZoneDegrees * 0.9f) == 0.0f);
  CHECK(motion::tiltFromDegrees(Tracker::kDeadZoneDegrees + 1.0f) > 0.0f);
  CHECK(motion::tiltFromDegrees(Tracker::kRangeDegrees) == 1.0f);
  // No jump at the edge of the dead zone.
  CHECK(motion::tiltFromDegrees(Tracker::kDeadZoneDegrees + 0.01f) < 0.01f);
}

TEST(motion_level_takes_the_current_angle_as_zero) {
  Tracker t;
  hold(t, tilted(10, 30), 1.0f);
  CHECK(t.tiltY() > 0.5f);
  t.level();
  CHECK(t.tiltX() == 0.0f);
  CHECK(t.tiltY() == 0.0f);
  CHECK(near(t.offsetPitch(), 30.0f, 0.5f));
  // Tilting on from there reads from the new level.
  hold(t, tilted(10, 50), 1.0f);
  CHECK(t.tiltY() > 0.3f && t.tiltY() < 0.6f);
  // A saved level comes back as it was.
  Tracker u;
  u.setOffset(t.offsetRoll(), t.offsetPitch());
  hold(u, tilted(10, 30), 1.0f);
  CHECK(u.tiltY() == 0.0f);
}

TEST(motion_tilt_is_smoothed) {
  Tracker t;
  hold(t, tilted(0, 0), 0.5f);
  t.update(tilted(30, 0), kDt);
  // One reading moves it only part of the way.
  CHECK(t.tiltX() < 0.3f);
  hold(t, tilted(30, 0), 0.5f);
  CHECK(t.tiltX() > 0.6f);
}

TEST(motion_shake_counts_once_and_dies_away) {
  Tracker t;
  hold(t, tilted(0, 0), 0.5f);
  // A shake: fast spin back and forth for a tenth of a second.
  for (int i = 0; i < 10; ++i) {
    Reading r = tilted(0, 0);
    r.gz = (i & 1) ? 900.0f : -900.0f;
    r.ax += (i & 1) ? 1.5f : -1.5f;
    t.update(r, kDt);
  }
  CHECK_EQ(t.shakes(), 1);
  CHECK(t.shake() > 0.9f);
  // The jolts don't tip the tilt.
  CHECK(std::fabs(t.tiltX()) < 0.1f);
  hold(t, tilted(0, 0), 1.0f);
  CHECK(t.shake() < 0.05f);
  CHECK_EQ(t.shakes(), 1);
}

TEST(motion_shakes_need_a_gap) {
  Tracker t;
  Reading fast = tilted(0, 0);
  fast.gz = 1000.0f;
  Reading still = tilted(0, 0);
  // Two bursts 0.1s apart are one shake; one 0.5s later is another.
  t.update(fast, kDt);
  hold(t, still, 0.1f);
  t.update(fast, kDt);
  CHECK_EQ(t.shakes(), 1);
  hold(t, still, 0.5f);
  t.update(fast, kDt);
  CHECK_EQ(t.shakes(), 2);
}

TEST(motion_turning_slowly_is_not_a_shake) {
  Tracker t;
  // Tilting the board over half a second, as a player would.
  for (int i = 0; i <= 50; ++i) {
    Reading r = tilted(i * 0.8f, 0);
    r.gy = 80.0f;
    t.update(r, kDt);
  }
  CHECK_EQ(t.shakes(), 0);
  CHECK(t.shake() == 0.0f);
}

TEST(motion_publish_round_trip) {
  motion::Snapshot s;
  s.present = true;
  s.tiltX = 0.25f;
  s.tiltY = -0.5f;
  s.shake = 0.75f;
  s.shakes = 7;
  motion::publish(s);
  const motion::Snapshot got = motion::current();
  CHECK(got.present);
  CHECK(got.tiltX == 0.25f);
  CHECK(got.tiltY == -0.5f);
  CHECK(got.shake == 0.75f);
  CHECK_EQ(got.shakes, 7);
  motion::publish(motion::Snapshot{});
  CHECK(!motion::current().present);
  CHECK(motion::current().tiltX == 0.0f);
}
