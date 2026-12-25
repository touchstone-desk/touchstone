#pragma once
#import <Cocoa/Cocoa.h>
#include <Carbon/Carbon.h>

@interface SlateCaptureSurface : NSView
@end
@implementation SlateCaptureSurface
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)dirtyRect {
  NSBezierPath *shape = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 1, 1)
    xRadius:22 yRadius:22];
  [[NSColor colorWithCalibratedWhite:.10 alpha:.99] setFill];
  [shape fill];
  [[NSColor colorWithCalibratedWhite:.28 alpha:1] setStroke];
  shape.lineWidth = 1;
  [shape stroke];
  NSBezierPath *mark = [NSBezierPath bezierPath];
  for (int i=0; i<3; ++i) {
    [mark moveToPoint:NSMakePoint(27+i*8, 35)];
    [mark lineToPoint:NSMakePoint(32+i*8, 22)];
  }
  [[NSColor colorWithCalibratedRed:.82 green:.96 blue:.47 alpha:1] setStroke];
  mark.lineWidth = 3.5;
  mark.lineCapStyle = NSLineCapStyleRound;
  [mark stroke];
}
@end

@interface SlateQuickPanel : NSPanel <NSTextFieldDelegate> {
  EventHotKeyRef captureHotKey;
  EventHandlerRef captureHandler;
  id outsideMonitor;
  id insideMonitor;
  NSRunningApplication *previousApplication;
  __weak NSWindow *previousWindow;
}
@property(nonatomic, copy, readonly) NSString *shortcutLabel;
@property(nonatomic, copy) NSString *(^submitCapture)(NSString *);
@property(nonatomic, strong) NSTextField *captureField;
@property(nonatomic, strong) NSTextField *captureHint;
- (instancetype)initWithSubmit:(NSString *(^)(NSString *text))submit;
- (void)showCapture:(id)sender;
- (void)dismissCapture;
@end

static OSStatus slateCaptureHotKey(EventHandlerCallRef next, EventRef event, void *context) {
  EventHotKeyID identifier;
  OSStatus result = GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID,
    nullptr, sizeof(identifier), nullptr, &identifier);
  if (result != noErr || identifier.signature != 0x534C4154 || identifier.id != 1)
    return eventNotHandledErr;
  SlateQuickPanel *panel = (__bridge SlateQuickPanel *)context;
  [panel showCapture:nil];
  return noErr;
}

@implementation SlateQuickPanel
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return NO; }
- (instancetype)initWithSubmit:(NSString *(^)(NSString *text))submit {
  self = [super initWithContentRect:NSMakeRect(0,0,620,164)
    styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
    backing:NSBackingStoreBuffered defer:NO];
  if (!self) return nil;
  self.submitCapture = submit;
  self.title = @"New note";
  self.accessibilityLabel = @"New note";
  self.opaque = NO;
  self.backgroundColor = NSColor.clearColor;
  self.hasShadow = YES;
  self.hidesOnDeactivate = NO;
  self.releasedWhenClosed = NO;
  self.level = NSFloatingWindowLevel;
  self.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces |
    NSWindowCollectionBehaviorFullScreenAuxiliary;
  self.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
  self.contentView = [[SlateCaptureSurface alloc] initWithFrame:NSMakeRect(0,0,620,164)];
  NSTextField *heading = [NSTextField labelWithString:@"TOUCHSTONE  /  NEW NOTE"];
  heading.frame = NSMakeRect(62,20,400,20);
  heading.font = [NSFont systemFontOfSize:11 weight:NSFontWeightSemibold];
  heading.textColor = [NSColor colorWithCalibratedWhite:.68 alpha:1];
  [self.contentView addSubview:heading];
  self.captureField = [[NSTextField alloc] initWithFrame:NSMakeRect(27,55,566,43)];
  self.captureField.font = [NSFont systemFontOfSize:26 weight:NSFontWeightRegular];
  self.captureField.placeholderString = @"What’s on your mind?";
  self.captureField.accessibilityLabel = @"What’s on your mind?";
  self.captureField.textColor = [NSColor colorWithCalibratedWhite:.96 alpha:1];
  self.captureField.backgroundColor = NSColor.clearColor;
  self.captureField.drawsBackground = NO;
  self.captureField.bordered = NO;
  self.captureField.focusRingType = NSFocusRingTypeNone;
  self.captureField.usesSingleLineMode = YES;
  self.captureField.lineBreakMode = NSLineBreakByClipping;
  self.captureField.delegate = self;
  self.captureField.target = self;
  self.captureField.action = @selector(sendCapture:);
  [self.contentView addSubview:self.captureField];
  self.captureHint = [NSTextField labelWithString:@"Return to send     ·     Esc to cancel"];
  self.captureHint.frame = NSMakeRect(29,123,564,20);
  self.captureHint.font = [NSFont systemFontOfSize:12];
  self.captureHint.textColor = [NSColor colorWithCalibratedWhite:.58 alpha:1];
  [self.contentView addSubview:self.captureHint];
  NSButton *send = [NSButton buttonWithTitle:@"Send  ↩" target:self action:@selector(sendCapture:)];
  send.frame = NSMakeRect(505,115,90,32);
  send.autoresizingMask = NSViewMinXMargin;
  [self.contentView addSubview:send];

  _shortcutLabel = @"⌘D (here only)";
  EventTypeSpec eventType = {kEventClassKeyboard, kEventHotKeyPressed};
  if (InstallApplicationEventHandler(&slateCaptureHotKey,1,&eventType,
        (__bridge void *)self,&captureHandler) == noErr) {
    EventHotKeyID keyID = {0x534C4154,1};
    OSStatus registered = RegisterEventHotKey(kVK_ANSI_D, cmdKey, keyID,
      GetApplicationEventTarget(),0,&captureHotKey);
    if (registered == noErr) _shortcutLabel = @"⌘D";
  }
  return self;
}
- (void)showCapture:(id)sender {
  if (self.visible) { [self makeKeyAndOrderFront:nil]; [self makeFirstResponder:self.captureField]; return; }
  previousApplication = NSWorkspace.sharedWorkspace.frontmostApplication;
  previousWindow = NSApp.keyWindow;
  NSPoint mouse = NSEvent.mouseLocation;
  NSScreen *screen = NSScreen.mainScreen;
  for (NSScreen *candidate in NSScreen.screens)
    if (NSPointInRect(mouse,candidate.frame)) { screen=candidate; break; }
  NSRect visible = screen.visibleFrame;
  CGFloat width = MIN(620.,visible.size.width-32);
  [self setContentSize:NSMakeSize(width,164)];
  self.captureField.frame = NSMakeRect(27,55,width-54,43);
  self.captureHint.frame = NSMakeRect(29,123,width-146,20);
  [self setFrameOrigin:NSMakePoint(NSMidX(visible)-width/2,NSMinY(visible)+visible.size.height*.64)];
  self.captureHint.stringValue = @"Return to send     ·     Esc to cancel";
  self.captureHint.textColor = [NSColor colorWithCalibratedWhite:.58 alpha:1];
  [self makeKeyAndOrderFront:nil];
  [self makeFirstResponder:self.captureField];
  __weak SlateQuickPanel *weakSelf = self;
  outsideMonitor = [NSEvent addGlobalMonitorForEventsMatchingMask:
    NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown handler:^(NSEvent *event) {
      [weakSelf dismissCapture];
    }];
  insideMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:
    NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown handler:^NSEvent *(NSEvent *event) {
      if (event.window != weakSelf) [weakSelf dismissCapture];
      return event;
    }];
}
- (void)dismissCapture {
  [self orderOut:nil];
  if (outsideMonitor) { [NSEvent removeMonitor:outsideMonitor]; outsideMonitor=nil; }
  if (insideMonitor) { [NSEvent removeMonitor:insideMonitor]; insideMonitor=nil; }
}
- (void)sendCapture:(id)sender {
  if (!self.visible) return;
  NSString *input = self.captureField.currentEditor.string ?: self.captureField.stringValue;
  NSString *error = self.submitCapture ? self.submitCapture(input)
                                      : @"Touchstone is still starting. Try again.";
  if (error) {
    self.captureHint.stringValue = error;
    self.captureHint.textColor = [NSColor colorWithCalibratedRed:1 green:.64 blue:.48 alpha:1];
    return;
  }
  NSRunningApplication *previous = previousApplication;
  NSWindow *window = previousWindow;
  [self dismissCapture];
  self.captureField.stringValue = @"";
  if (previous.processIdentifier == NSProcessInfo.processInfo.processIdentifier)
    [window makeKeyWindow];
  else if (!previous.terminated)
    [previous activateWithOptions:0];
}
- (void)cancelOperation:(id)sender { [self dismissCapture]; self.captureField.stringValue = @""; }
- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView
    doCommandBySelector:(SEL)selector {
  if (selector == @selector(cancelOperation:)) { [self cancelOperation:self]; return YES; }
  if (selector == @selector(insertNewline:)) { [self sendCapture:nil]; return YES; }
  return NO;
}
- (BOOL)performKeyEquivalent:(NSEvent *)event {
  if ((event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask) == NSEventModifierFlagCommand) {
    NSString *key = event.charactersIgnoringModifiers.lowercaseString;
    NSDictionary *commands = @{@"v":@"paste:",@"a":@"selectAll:",@"x":@"cut:",@"c":@"copy:",@"z":@"undo:"};
    NSString *command = commands[key];
    if (command && [self.firstResponder respondsToSelector:NSSelectorFromString(command)]) {
      [NSApp sendAction:NSSelectorFromString(command) to:self.firstResponder from:self];
      return YES;
    }
  }
  return [super performKeyEquivalent:event];
}
- (void)dealloc {
  if (captureHotKey) UnregisterEventHotKey(captureHotKey);
  if (captureHandler) RemoveEventHandler(captureHandler);
  if (outsideMonitor) [NSEvent removeMonitor:outsideMonitor];
  if (insideMonitor) [NSEvent removeMonitor:insideMonitor];
}
@end
