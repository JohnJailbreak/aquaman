ARCHS := arm64 arm64e
TARGET := iphone:clang:16.5:16.0
THEOS_PACKAGE_SCHEME ?= rootless
THEOS_PLATFORM_DEB_COMPRESSION_TYPE := xz

include $(THEOS)/makefiles/common.mk

AQ_FLAGS := -ICore -IHID -IRuntime -IShared -Wall -Wextra -Werror
AQ_SHARED := Shared/AQStore.m Core/AQSettings.c
TWEAK_NAME := Aquaman AquamanFeedback

Aquaman_FILES := Aquaman.x Runtime/AQIO.m Runtime/AQRuntime.m Runtime/AQDiagnostics.m \
    Core/AQEngine.c Core/AQClassifier.c Core/AQCalibration.c HID/AQHID.c $(AQ_SHARED)
Aquaman_CFLAGS := $(AQ_FLAGS) -fobjc-arc
Aquaman_FRAMEWORKS := Foundation CoreFoundation

AquamanFeedback_FILES := Feedback/AQFeedback.m Core/AQCalibration.c $(AQ_SHARED)
AquamanFeedback_CFLAGS := $(AQ_FLAGS) -fobjc-arc
AquamanFeedback_FRAMEWORKS := UIKit Foundation CoreFoundation CoreMotion QuartzCore

include $(THEOS_MAKE_PATH)/tweak.mk

BUNDLE_NAME := AquamanPrefs
AquamanPrefs_FILES := Preferences/AQControllers.m Core/AQCalibration.c $(AQ_SHARED)
AquamanPrefs_INSTALL_PATH := /Library/PreferenceBundles
AquamanPrefs_RESOURCE_DIRS := Preferences/Resources
AquamanPrefs_CFLAGS := $(AQ_FLAGS) -fobjc-arc
AquamanPrefs_FRAMEWORKS := UIKit Foundation CoreFoundation
AquamanPrefs_PRIVATE_FRAMEWORKS := Preferences

include $(THEOS_MAKE_PATH)/bundle.mk

# dm.pl may preserve the build user's numeric UID/GID even with root/wheel names.
after-package::
	@python3 tools/normalize_owner.py "$(__THEOS_LAST_PACKAGE_FILENAME)"
