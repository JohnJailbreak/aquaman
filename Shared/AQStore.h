#pragma once

#import <Foundation/Foundation.h>
#include "AQCalibration.h"
#include <notify.h>

#define AQ_DOMAIN "com.johnjailbreak.aquaman"
#define AQ_CHANGED AQ_DOMAIN ".settings-changed"
#define AQ_STATUS AQ_DOMAIN ".status-changed"
#define AQ_RECORD AQ_DOMAIN ".record"
#define AQ_GRAVITY AQ_DOMAIN ".gravity"
#define AQ_PING AQ_DOMAIN ".ping"
#define AQ_FEEDBACK AQ_DOMAIN ".feedback"
#define AQ_LOG_READY AQ_DOMAIN ".log-ready"
#define AQ_LOG_PATH "/var/mobile/Library/Logs/Aquaman.log"
#define AQ_LOG_LIMIT (512 * 1024)

extern NSString *const AQPreferencesDomain;
extern NSString *const AQRuntimeDomain;
extern NSString *const AQCalibrationDomain;
extern NSString *const AQRequestDomain;

NSDictionary *AQRead(NSString *domain);
BOOL AQWrite(NSString *domain, NSDictionary *changes);
AQSettings AQReadSettings(void);
BOOL AQSaveSettings(AQSettings settings);
BOOL AQSaveMode(BOOL enabled);
NSString *AQStartRequest(AQLabel label);
NSDictionary *AQEncodeProfile(AQProfile profile);
AQProfile AQDecodeProfile(NSDictionary *profile, AQLabel label);
BOOL AQAppendLog(NSString *text);
uint64_t AQGravityWord(double x, double y, double aspect);
AQGravity AQGravityFromWord(uint64_t word);
