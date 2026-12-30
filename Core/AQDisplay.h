#pragma once
#include "AQEngine.h"

// Only the viewer worker and SpringBoard use this interface. The input path
// neither writes an overlay buffer nor checks whether a viewer is connected.
enum { AQDisplayPairs = AQ_PATHS / 2, AQDisplayFreshMS = 150 };
#define AQ_DISPLAY_HOLD_MS 160.0
typedef enum { AQNoDot, AQGreen, AQRed } AQColor;
typedef struct { double x, y; AQColor color; } AQDot;
typedef struct { AQDot dots[AQ_PATHS]; } AQDisplay;
typedef struct { uint64_t header, pairs[AQDisplayPairs]; } AQDisplayFrame;

void AQSampleDisplay(const AQEngine *engine, double since, double now, AQDisplay *output);
AQDisplayFrame AQPackDisplay(const AQDisplay *display, uint64_t requestMS);
bool AQUnpackDisplay(const AQDisplayFrame *frame, uint64_t since, uint64_t now, AQDisplay *output);
