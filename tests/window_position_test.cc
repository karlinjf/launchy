#include <gtest/gtest.h>

#include "core/window_position.h"

namespace launchy {
namespace {

constexpr QSize kBarSize(660, 74);

TEST(WindowPositionTest, FreshLaunchUsesDefaultTopCenteredPosition) {
  const QRect primary(0, 0, 1280, 800);
  const QPoint pos = ComputeLauncherPosition(
      kBarSize, {primary}, primary, std::nullopt, std::nullopt, false, false);
  EXPECT_EQ(pos, QPoint(310, 160));
}

TEST(WindowPositionTest, RemembersDraggedPositionOnSingleMonitor) {
  const QRect primary(0, 0, 1920, 1080);
  const QPoint pos = ComputeLauncherPosition(kBarSize, {primary}, primary, 140,
                                             420, false, false);
  EXPECT_EQ(pos, QPoint(140, 420));
}

TEST(WindowPositionTest, RemembersNegativeSecondaryMonitorPosition) {
  const QRect left_screen(-1920, 0, 1920, 1080);
  const QRect primary(0, 0, 1920, 1080);
  const QPoint pos =
      ComputeLauncherPosition(kBarSize, {left_screen, primary}, primary, -1400,
                              300, false, false);
  EXPECT_EQ(pos, QPoint(-1400, 300));
}

TEST(WindowPositionTest, HorizontalCenteringKeepsSavedYOnSecondaryMonitor) {
  const QRect left_screen(-1920, 0, 1920, 1080);
  const QRect primary(0, 0, 1920, 1080);
  const QPoint pos =
      ComputeLauncherPosition(kBarSize, {left_screen, primary}, primary, -1400,
                              300, true, false);
  // Centered X on left_screen: -1920 + (1920 - 660) / 2 = -1290
  EXPECT_EQ(pos, QPoint(-1290, 300));
}

TEST(WindowPositionTest, VerticalCenteringKeepsSavedX) {
  const QRect primary(0, 0, 1920, 1080);
  const QPoint pos = ComputeLauncherPosition(kBarSize, {primary}, primary, 200,
                                             120, false, true);
  // Centered Y on primary: (1080 - 74) / 2 = 503
  EXPECT_EQ(pos, QPoint(200, 503));
}

TEST(WindowPositionTest, BothCenteredFollowsCursorScreen) {
  const QRect left_screen(-1920, 0, 1920, 1080);
  const QRect primary(0, 0, 1920, 1080);
  const QPoint pos =
      ComputeLauncherPosition(kBarSize, {left_screen, primary}, primary, -1400,
                              300, true, true);
  EXPECT_EQ(pos, QPoint(630, 503));
}

TEST(WindowPositionTest, DisconnectedMonitorFallsBackToDefaultOnCursorScreen) {
  const QRect primary(0, 0, 1920, 1080);
  const QPoint pos = ComputeLauncherPosition(kBarSize, {primary}, primary,
                                             -1400, 300, false, false);
  // Default on 1920x1080: X = 630, Y = 1080 * 0.20 = 216
  EXPECT_EQ(pos, QPoint(630, 216));
}

TEST(WindowPositionTest, PartiallyOffscreenPositionIsClampedInsideScreen) {
  const QRect primary(0, 0, 1920, 1080);
  const QPoint pos = ComputeLauncherPosition(kBarSize, {primary}, primary, 1700,
                                             1050, false, false);
  EXPECT_EQ(pos, QPoint(1920 - 660, 1080 - 74));
}

}  // namespace
}  // namespace launchy
