#import "mac_curtain.h"

#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>

#include <math.h>
#include <signal.h>
#include <stdbool.h>

#if __has_feature(objc_arc)
#define NC_RELEASE(obj) ((void)(obj))
#else
#define NC_RELEASE(obj) [(obj) release]
#endif

static volatile sig_atomic_t g_nc_signal_received = 0;

static void nc_handle_signal(int signo) {
	(void)signo;
	g_nc_signal_received = 1;
}

@interface NightCurtainWindow : NSWindow
@end

@implementation NightCurtainWindow

- (BOOL)canBecomeKeyWindow {
	return YES;
}

- (BOOL)canBecomeMainWindow {
	return YES;
}

@end

@interface NightCurtainController : NSObject {
@private
	NSMutableArray<NSWindow *> *_windows;
	id _localMonitor;
	id _globalMonitor;
	id _screenObserver;
	NSTimer *_pollTimer;
	NSTimeInterval _startUptime;
	NSTimeInterval _armSeconds;
	NSTimeInterval _deadlineSeconds;
	double _moveThresholdPx;
	NSPoint _armedMousePos;
	double _prevIdleSeconds;
	BOOL _armed;
	BOOL _cursorHidden;
	BOOL _dismissed;
}

- (instancetype)initWithArmMs:(int)armMs
              moveThresholdPx:(double)moveThresholdPx
                   maxSeconds:(int)maxSeconds
                   selfTestMs:(int)selfTestMs;
- (BOOL)start;
- (void)dismiss;
- (void)cleanup;

@end

@implementation NightCurtainController

- (instancetype)initWithArmMs:(int)armMs
              moveThresholdPx:(double)moveThresholdPx
                   maxSeconds:(int)maxSeconds
                   selfTestMs:(int)selfTestMs {
	self = [super init];
	if (self == nil) {
		return nil;
	}
	_windows = [[NSMutableArray alloc] init];
	_localMonitor = nil;
	_globalMonitor = nil;
	_screenObserver = nil;
	_pollTimer = nil;
	_startUptime = [[NSProcessInfo processInfo] systemUptime];
	_armSeconds = armMs > 0 ? ((double)armMs / 1000.0) : 0.0;
	_moveThresholdPx = moveThresholdPx >= 1.0 ? moveThresholdPx : 1.0;

	double maxLimit = maxSeconds > 0 ? (double)maxSeconds : 0.0;
	double testLimit = selfTestMs > 0 ? ((double)selfTestMs / 1000.0) : 0.0;
	if (maxLimit > 0.0 && testLimit > 0.0) {
		_deadlineSeconds = maxLimit < testLimit ? maxLimit : testLimit;
	} else if (maxLimit > 0.0) {
		_deadlineSeconds = maxLimit;
	} else {
		_deadlineSeconds = testLimit;
	}

	_armedMousePos = NSZeroPoint;
	_prevIdleSeconds = -1.0;
	_armed = NO;
	_cursorHidden = NO;
	_dismissed = NO;
	return self;
}

- (void)dealloc {
	[self cleanup];
	NC_RELEASE(_windows);
	_windows = nil;
#if !__has_feature(objc_arc)
	[super dealloc];
#endif
}

- (void)closeWindows {
	for (NSWindow *window in _windows) {
		[window orderOut:nil];
		[window close];
	}
	[_windows removeAllObjects];
}

- (BOOL)rebuildWindows {
	[self closeWindows];
	NSArray<NSScreen *> *screens = [NSScreen screens];
	if (screens == nil || [screens count] == 0) {
		return NO;
	}

	/*
	 * Stay at NSStatusWindowLevel + 1 (26): above normal windows, Dock, and menu
	 * bar, but strictly below CGShieldingWindowLevel and OS emergency dialogs
	 * (Force Quit, Lock Screen, Power) so the user can never be locked out.
	 */
	const NSWindowLevel curtainLevel = NSStatusWindowLevel + 1;
	const NSWindowCollectionBehavior behavior =
		NSWindowCollectionBehaviorCanJoinAllSpaces |
		NSWindowCollectionBehaviorFullScreenAuxiliary |
		NSWindowCollectionBehaviorStationary |
		NSWindowCollectionBehaviorIgnoresCycle;

	NSWindow *primaryWindow = nil;
	for (NSScreen *screen in screens) {
		NSRect frame = [screen frame];
		NightCurtainWindow *window = [[NightCurtainWindow alloc]
			initWithContentRect:frame
			          styleMask:NSWindowStyleMaskBorderless
			            backing:NSBackingStoreBuffered
			              defer:NO];
		if (window == nil) {
			continue;
		}
		[window setReleasedWhenClosed:NO];
		[window setBackgroundColor:[NSColor blackColor]];
		[window setOpaque:YES];
		[window setHasShadow:NO];
		[window setLevel:curtainLevel];
		[window setCollectionBehavior:behavior];
		[window setAcceptsMouseMovedEvents:YES];
		[window setIgnoresMouseEvents:NO];
		[window setFrame:frame display:YES];
		[window orderFrontRegardless];
		if (primaryWindow == nil) {
			primaryWindow = window;
		}
		[_windows addObject:window];
		NC_RELEASE(window);
	}

	if (primaryWindow != nil) {
		[primaryWindow makeKeyAndOrderFront:nil];
	}
	return [_windows count] > 0;
}

- (void)armNow {
	if (_armed) {
		return;
	}
	_armed = YES;
	_armedMousePos = [NSEvent mouseLocation];
	_prevIdleSeconds = CGEventSourceSecondsSinceLastEventType(
		kCGEventSourceStateCombinedSessionState,
		kCGAnyInputEventType
	);
}

- (BOOL)pointerExceededThreshold {
	NSPoint current = [NSEvent mouseLocation];
	double dx = (double)current.x - (double)_armedMousePos.x;
	double dy = (double)current.y - (double)_armedMousePos.y;
	return hypot(dx, dy) >= _moveThresholdPx;
}

- (BOOL)shouldDismissForEvent:(NSEvent *)event {
	if (_dismissed || !_armed || event == nil) {
		return NO;
	}
	NSEventType type = [event type];
	if (type == NSEventTypeMouseMoved) {
		return [self pointerExceededThreshold];
	}
	return YES;
}

- (void)handlePollTick:(NSTimer *)timer {
	(void)timer;
	if (_dismissed) {
		return;
	}
	if (g_nc_signal_received != 0) {
		[self dismiss];
		return;
	}

	NSTimeInterval elapsed = [[NSProcessInfo processInfo] systemUptime] - _startUptime;
	if (_deadlineSeconds > 0.0 && elapsed >= _deadlineSeconds) {
		[self dismiss];
		return;
	}

	if (!_armed) {
		if (elapsed >= _armSeconds) {
			[self armNow];
		}
		return;
	}

	if ([self pointerExceededThreshold]) {
		[self dismiss];
		return;
	}

	double currentIdle = CGEventSourceSecondsSinceLastEventType(
		kCGEventSourceStateCombinedSessionState,
		kCGAnyInputEventType
	);
	if (currentIdle >= 0.0 && _prevIdleSeconds >= 0.0 && currentIdle < (_prevIdleSeconds - 0.05)) {
		[self dismiss];
		return;
	}
	_prevIdleSeconds = currentIdle;
}

- (BOOL)start {
	if (![self rebuildWindows]) {
		return NO;
	}

	[NSCursor hide];
	_cursorHidden = YES;

	if (_armSeconds <= 0.0) {
		[self armNow];
	}

	const NSEventMask inputMask =
		NSEventMaskMouseMoved |
		NSEventMaskLeftMouseDown |
		NSEventMaskRightMouseDown |
		NSEventMaskOtherMouseDown |
		NSEventMaskLeftMouseDragged |
		NSEventMaskRightMouseDragged |
		NSEventMaskOtherMouseDragged |
		NSEventMaskKeyDown |
		NSEventMaskFlagsChanged |
		NSEventMaskScrollWheel;

	NightCurtainController *controller = self;

	_localMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:inputMask
	                                                      handler:^NSEvent *(NSEvent *event) {
		if ([controller shouldDismissForEvent:event]) {
			[controller dismiss];
			return nil;
		}
		return event;
	}];

	_globalMonitor = [NSEvent addGlobalMonitorForEventsMatchingMask:inputMask
	                                                        handler:^(NSEvent *event) {
		if ([controller shouldDismissForEvent:event]) {
			[controller dismiss];
		}
	}];

	_screenObserver = [[NSNotificationCenter defaultCenter]
		addObserverForName:NSApplicationDidChangeScreenParametersNotification
		            object:nil
		             queue:[NSOperationQueue mainQueue]
		        usingBlock:^(NSNotification *note) {
			(void)note;
			if (!controller->_dismissed) {
				[controller rebuildWindows];
			}
		}];

	_pollTimer = [NSTimer timerWithTimeInterval:0.10
	                                     target:self
	                                   selector:@selector(handlePollTick:)
	                                   userInfo:nil
	                                    repeats:YES];
#if !__has_feature(objc_arc)
	[_pollTimer retain];
#endif
	[[NSRunLoop currentRunLoop] addTimer:_pollTimer forMode:NSRunLoopCommonModes];

#if defined(__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
	[NSApp activate];
#else
	[NSApp activateIgnoringOtherApps:YES];
#endif

	return YES;
}

- (void)cleanup {
	if (_pollTimer != nil) {
		[_pollTimer invalidate];
		NC_RELEASE(_pollTimer);
		_pollTimer = nil;
	}
	if (_localMonitor != nil) {
		[NSEvent removeMonitor:_localMonitor];
		_localMonitor = nil;
	}
	if (_globalMonitor != nil) {
		[NSEvent removeMonitor:_globalMonitor];
		_globalMonitor = nil;
	}
	if (_screenObserver != nil) {
		[[NSNotificationCenter defaultCenter] removeObserver:_screenObserver];
		_screenObserver = nil;
	}
	[self closeWindows];
	if (_cursorHidden) {
		[NSCursor unhide];
		_cursorHidden = NO;
	}
}

- (void)dismiss {
	if (_dismissed) {
		return;
	}
	_dismissed = YES;
	[self cleanup];
	[NSApp stop:nil];
	NSEvent *wakeEvent = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
	                                        location:NSZeroPoint
	                                   modifierFlags:0
	                                       timestamp:0.0
	                                    windowNumber:0
	                                         context:nil
	                                         subtype:0
	                                           data1:0
	                                           data2:0];
	if (wakeEvent != nil) {
		[NSApp postEvent:wakeEvent atStart:YES];
	}
}

@end

int nc_run_mac_curtain(int arm_ms, double move_threshold_px, int max_seconds, int self_test_ms) {
	struct sigaction action;
	struct sigaction prev_int;
	struct sigaction prev_term;
	bool installed_int = false;
	bool installed_term = false;

	g_nc_signal_received = 0;
	action.sa_handler = nc_handle_signal;
	sigemptyset(&action.sa_mask);
	action.sa_flags = 0;

	if (sigaction(SIGINT, &action, &prev_int) == 0) {
		installed_int = true;
	}
	if (sigaction(SIGTERM, &action, &prev_term) == 0) {
		installed_term = true;
	}

	int status = 0;
	@autoreleasepool {
		NSApplication *app = [NSApplication sharedApplication];
		if (app == nil) {
			status = 1;
		} else {
			[app setActivationPolicy:NSApplicationActivationPolicyAccessory];
			NightCurtainController *controller = [[NightCurtainController alloc]
				initWithArmMs:arm_ms
				moveThresholdPx:move_threshold_px
				     maxSeconds:max_seconds
				     selfTestMs:self_test_ms];
			if (controller == nil || ![controller start]) {
				status = 1;
			} else {
				[app run];
				[controller cleanup];
			}
			NC_RELEASE(controller);
		}
	}

	if (installed_int) {
		sigaction(SIGINT, &prev_int, NULL);
	}
	if (installed_term) {
		sigaction(SIGTERM, &prev_term, NULL);
	}
	return status;
}
