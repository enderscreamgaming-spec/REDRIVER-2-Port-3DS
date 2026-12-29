#pragma once
#include <stdint.h>

void R2RuntimeResetDetail();
void R2RuntimeState(int state);
void R2RuntimePresent(bool presented, unsigned droppedVertices);
void R2RuntimeGameFrame(uint64_t workTicks);
void R2RuntimePad(uint32_t* held, int16_t* circleX, int16_t* circleY);
void R2_3DS_SetGamePacing(bool enabled);
void R2_3DS_PacePresentation();
uint64_t R2_3DS_FrameWaitTicks();
