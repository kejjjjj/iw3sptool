#pragma once

struct cg_s;

void CG_OffsetFirstPersonView(cg_s* cgs);
void CG_OffsetThirdPersonViewASM();
void CG_OffsetThirdPersonView();
void CG_AddViewWeapon(int localClientNum);
void CG_DrawGrenadeIndicators(int localClientNum);


void RB_RenderPlayerHitboxes();
