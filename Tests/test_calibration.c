#include "AQCalibration.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void) {
    AQSettings s = AQDefaults(), proposed;
    AQCapture c = {0};
    AQProfile water = AQProfileFor(&c, AQWater);
    AQProfile finger = AQProfileFor(&c, AQFinger);
    assert(!AQSuggest(&s, &water, &finger, &proposed));
    AQSummary sample = { .verdict=AQWaterSample, .minorMean=.5, .quality=-1, .density=-1,
                         .irregularity=-1, .ms=12, .excursion=.0006 };
    for (int i = 0; i < 20; i++) {
        sample.majorMean = 1 + (i % 2) * .2;
        AQCollect(&c, &sample);
    }
    water = AQProfileFor(&c, AQWater);
    assert(water.count == 20 && water.metric[AQMajor].median == 1.1);
    assert(water.metric[AQQuality].n == 0);
    assert(AQSuggest(&s, &water, &finger, &proposed) && proposed.jitter < s.jitter);
    c = (AQCapture){0};
    sample.verdict = AQFingerSample; sample.ms = 56; sample.minorMean = 4;
    sample.majorMean = 5; sample.excursion = .05;
    for (int i = 0; i < 10; i++) AQCollect(&c, &sample);
    finger = AQProfileFor(&c, AQFinger);
    assert(AQSuggest(&s, &water, &finger, &proposed) >= 5 && AQValid(&proposed));
    assert(proposed.minMajor > 1.2 && proposed.minMajor < 5 && proposed.maxMajor > 5);
    assert(proposed.minMinor > .5 && proposed.minMinor < 4 && proposed.maxMinor > 4);
    assert(proposed.tapMs > 12 && proposed.tapMs < 56);
    assert(proposed.minQuality == s.minQuality && proposed.shortcut == s.shortcut);
    for (int i = 0; i < 600; ++i) AQCollect(&c, &sample);
    assert(c.count == AQ_SAMPLE_CAP && c.total == 610);
    finger.metric[AQMajor].low = NAN;
    AQSuggest(&s, &water, &finger, &proposed);
    assert(AQValid(&proposed) && proposed.minMajor == s.minMajor);
    puts("Calibration profiles, separation, bounds, missing fields and storage limits passed");
}
