#pragma once
#include "art.h"

namespace art::table {
// Recessed diorama court: retain the physical case, with scenery below flight.
inline constexpr float landscapeZ=-86.f;
void astrolabe(Draw &draw,float x,float y,int stage,float clock,bool title,float radius=70.f);
void beamCore(Draw &draw,const pact::Laser &laser);
void chassis(Draw &draw, int stage, const pact::Simulation *run, float clock);
void contactShadow(Draw &draw, float x, float y, float radius);
void sanctuary(Draw &draw, pact::Zone zone, float clock, bool occupied);
void pilotDrive(Draw &draw, const pact::Pilot &pilot, float clock);
void bossCrown(Draw &draw, const pact::Enemy &boss, int stage, float clock, float scale = 1);
void telegraph(Draw &draw, const pact::Enemy &enemy, float clock);
void laser(Draw &draw, const pact::Laser &laser, float clock);
void projectile(Draw &draw, const pact::Bullet &bullet,bool trails=true);
bool inside(float x, float y);
} // namespace art::table
