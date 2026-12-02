#pragma once
#include "art.h"

namespace art::table {
void chassis(Draw &draw, int stage, const pact::Simulation *run, float clock);
void contactShadow(Draw &draw, float x, float y, float radius);
void sanctuary(Draw &draw, pact::Zone zone, float clock, bool occupied);
void pilotDrive(Draw &draw, const pact::Pilot &pilot, float clock);
void bossCrown(Draw &draw, const pact::Enemy &boss, int stage, float clock, float scale = 1);
void telegraph(Draw &draw, const pact::Enemy &enemy, float clock);
void laser(Draw &draw, const pact::Laser &laser, float clock);
void projectile(Draw &draw, const pact::Bullet &bullet);
bool inside(float x, float y);
} // namespace art::table
