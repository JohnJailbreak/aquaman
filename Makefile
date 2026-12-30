ARCHS := arm64 arm64e
TARGET := iphone:clang:16.5:16.0
THEOS_PACKAGE_SCHEME ?= rootless
THEOS_PLATFORM_DEB_COMPRESSION_TYPE := xz

include $(THEOS)/makefiles/common.mk

AQ_FLAGS := -ICore -IHID -IRuntime -IShared -Wall -Wextra -Werror
AQ_SHARED := Shared/AQStore.m Core/AQSettings.c
AQ_DISPLAY := Shared/AQChannel.c Core/AQDisplay.c
TWEAK_NAME := Aquaman AquamanFeedback

Aquaman_FILES := Aquaman.x Runtime/AQIO.m Runtime/AQRuntime.m Runtime/AQDiagnostics.m \
    Core/AQEngine.c Core/AQClassifier.c Core/AQCalibration.c HID/AQHID.c $(AQ_SHARED) \
    Runtime/AQPublisher.m $(AQ_DISPLAY)
Aquaman_CFLAGS := $(AQ_FLAGS) -fobjc-arc
Aquaman_FRAMEWORKS := Foundation CoreFoundation

AquamanFeedback_FILES := Feedback/AQFeedback.m Feedback/AQOverlay.m Core/AQCalibration.c \
    $(AQ_SHARED) $(AQ_DISPLAY)
AquamanFeedback_CFLAGS := $(AQ_FLAGS) -fobjc-arc
AquamanFeedback_FRAMEWORKS := UIKit Foundation CoreFoundation CoreMotion CoreGraphics QuartzCore

include $(THEOS_MAKE_PATH)/tweak.mk

BUNDLE_NAME := AquamanPrefs AquamanModule
AquamanPrefs_FILES := Preferences/AQControllers.m Core/AQCalibration.c $(AQ_SHARED)
AquamanPrefs_INSTALL_PATH := /Library/PreferenceBundles
AquamanPrefs_RESOURCE_DIRS := Preferences/Resources
AquamanPrefs_CFLAGS := $(AQ_FLAGS) -fobjc-arc
AquamanPrefs_FRAMEWORKS := UIKit Foundation CoreFoundation
AquamanPrefs_PRIVATE_FRAMEWORKS := Preferences

# CCSupport discovers bundles here. Neither injected library loads this bundle.
AquamanModule_FILES := ControlCenter/AQShowerModule.m Core/AQCalibration.c $(AQ_SHARED)
AquamanModule_INSTALL_PATH := /Library/ControlCenter/Bundles
AquamanModule_RESOURCE_DIRS := ControlCenter/Resources
AquamanModule_CFLAGS := $(AQ_FLAGS) -fobjc-arc
AquamanModule_FRAMEWORKS := UIKit Foundation CoreFoundation
AquamanModule_PRIVATE_FRAMEWORKS := ControlCenterUIKit

include $(THEOS_MAKE_PATH)/bundle.mk

# dm.pl may preserve the build user's numeric UID/GID even with root/wheel names.
after-package::
	@python3 tools/normalize_owner.py "$(__THEOS_LAST_PACKAGE_FILENAME)"
