// Touchstone for Mac: catches notes, draws the screen, and keeps the display on your desk current.
#import <Cocoa/Cocoa.h>
#include <lvgl.h>
#include <cassert>
#include <cmath>
#include <initializer_list>

static NSBitmapImageRep *frame;
static lv_display_t *display;
static int canvasWidth = 800, canvasHeight = 480;
static bool dirty;

// Notes, the private key and the last design sent. Early prototypes used another name.
static NSURL *dataFolder() {
  const char *chosen = getenv("TOUCHSTONE_FOLDER");
  if (chosen) return [NSURL fileURLWithPath:@(chosen) isDirectory:YES];
  NSURL *support = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject;
  NSURL *early = [support URLByAppendingPathComponent:@"Slate Desk" isDirectory:YES];
  return [NSFileManager.defaultManager fileExistsAtPath:[early URLByAppendingPathComponent:@"pair.key"].path] ? early :
    [support URLByAppendingPathComponent:@"Touchstone" isDirectory:YES];
}
static NSURL *ownFolder() { // the design you may edit
  const char *chosen = getenv("TOUCHSTONE_DESIGNS");
  return [NSURL fileURLWithPath:chosen ? @(chosen) : [NSHomeDirectory() stringByAppendingPathComponent:@"Touchstone"] isDirectory:YES];
}

#import "QuickPanel.h"
#include "Renderer.h"
#import <ServiceManagement/ServiceManagement.h>
#include "Link.h"
#include "Publish.h"
#include "Script.h"

static NSURL *designFile(NSString *name) {
  NSURL *own = [ownFolder() URLByAppendingPathComponent:@"screen.cjs"];
  if ([name isEqual:@"custom"] && [NSFileManager.defaultManager fileExistsAtPath:own.path]) return own;
  return [NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:
    [NSString stringWithFormat:@"design/%@.cjs",[name isEqual:@"custom"] ? @"screen" : name]];
}
static NSString *designProblem;
static NSData *layoutData(NSString *name) {
  NSString *problem = nil;
  NSData *json = compileDesign(designFile(name),dataFolder(),nil,&problem);
  designProblem = problem;
  return json;
}

static void flushFrame(lv_display_t *target, const lv_area_t *area, uint8_t *bytes) {
  auto *source = reinterpret_cast<uint16_t *>(bytes);
  for (int y = area->y1; y <= area->y2; ++y) {
    auto *destination = frame.bitmapData + y * frame.bytesPerRow + area->x1 * 3;
    for (int x = area->x1; x <= area->x2; ++x) {
      unsigned pixel = *source++;
      *destination++ = (pixel >> 11) * 255 / 31;
      *destination++ = ((pixel >> 5) & 63) * 255 / 63;
      *destination++ = (pixel & 31) * 255 / 31;
    }
  }
  dirty = true;
  lv_display_flush_ready(target);
}

static void setOrientation(bool portrait) {
  canvasWidth = portrait ? 480 : 800;
  canvasHeight = portrait ? 800 : 480;
  frame = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil pixelsWide:canvasWidth
    pixelsHigh:canvasHeight bitsPerSample:8 samplesPerPixel:3 hasAlpha:NO isPlanar:NO
    colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:canvasWidth * 3 bitsPerPixel:24];
  lv_display_set_resolution(display, canvasWidth, canvasHeight);
}

#include "Offer.h"
#include "Tests.h"

@interface DeskCanvas : NSView {
  NSPoint start;
  BOOL moved;
}
@end
@implementation DeskCanvas
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)rect {
  NSGraphicsContext.currentContext.imageInterpolation = NSImageInterpolationNone;
  [frame drawInRect:self.bounds fromRect:NSZeroRect operation:NSCompositingOperationCopy
           fraction:1 respectFlipped:YES hints:nil];
}
- (NSPoint)devicePoint:(NSEvent *)event {
  NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
  return NSMakePoint(p.x * canvasWidth / self.bounds.size.width,
                     p.y * canvasHeight / self.bounds.size.height);
}
- (void)mouseDown:(NSEvent *)event { start = [self devicePoint:event]; moved = NO; }
- (void)mouseDragged:(NSEvent *)event {
  NSPoint p = [self devicePoint:event];
  if (std::hypot(p.x - start.x, p.y - start.y) >= 12) moved = YES;
}
- (void)mouseUp:(NSEvent *)event {
  NSPoint p = [self devicePoint:event];
  if (!moved && std::hypot(p.x - start.x, p.y - start.y) < 12 &&
      p.x >= 0 && p.x < canvasWidth && p.y >= 0 && p.y < canvasHeight)
    clickLayout(p.x, p.y);
}
@end

@interface DeskRoot : NSView
@end
@implementation DeskRoot
- (BOOL)isFlipped { return YES; }
@end

@interface DeskController : NSObject <NSWindowDelegate, NSApplicationDelegate>
@property NSWindow *window;
@property DeskCanvas *canvas;
@property NSTextField *status;
@property NSArray<NSButton *> *layoutButtons;
@property NSButton *publishButton;
@property NSData *lastValid;
@property NSDate *customModified;
@property NSString *selected;
@property BOOL portrait;
@property(copy) void (^publishResult)(NSString *status);
@property(copy) void (^connect)(BOOL adding);
@property NSTimer *refreshTimer;
@property BOOL refreshing, refreshAgain;
@property (readonly) BOOL showsNotes;
- (void)showLayout:(NSString *)name;
- (BOOL)applyData:(NSData *)data name:(NSString *)name;
- (void)publish:(id)sender;
- (void)rotate:(id)sender;
- (void)refreshNotesAfter:(NSTimeInterval)delay;
- (void)pollCustom;
@end

@implementation DeskController
- (void)publish:(id)sender {
  if (!self.publishButton.enabled || !self.lastValid) return;
  BOOL builtIn = [self.selected isEqual:@"founder"];
  NSData *json = builtIn ? nil : self.lastValid;
  self.publishButton.enabled = NO;
  self.status.stringValue = @"Sending…";
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
    NSString *message = publishDesign(json,dataFolder(),15);
    dispatch_async(dispatch_get_main_queue(), ^{
      self.status.stringValue = message;
      self.publishButton.enabled = YES;
      if (self.publishResult) self.publishResult([message hasPrefix:@"Queued."] ? @"queued" : [message hasSuffix:@"on your Touchstone"] ? @"acknowledged" : @"failed");
      self.publishResult = nil;
    });
  });
}
- (BOOL)applyData:(NSData *)data name:(NSString *)name {
  NSString *page = activePage;
  bool same = [self.selected isEqual:name];
  if (!data || !renderLayout(data, self.portrait)) {
    self.status.stringValue = designProblem ? [@"screen.cjs: " stringByAppendingString:designProblem] : @"That screen can’t be drawn.";
    return NO;
  }
  // A new note must not close the page someone is reading.
  if (same && page && pages[page]) { activePage = page; drawLayout(); }
  self.selected = name;
  self.lastValid = data;
  NSArray *names = @[@"custom", @"founder", @"minimal"];
  for (NSUInteger i = 0; i < self.layoutButtons.count; ++i)
    self.layoutButtons[i].state = [name isEqual:names[i]] ? NSControlStateValueOn : NSControlStateValueOff;
  self.status.stringValue = [name isEqual:@"founder"] ? @"The example dashboard. Its meeting and agents are samples." :
    self.showsNotes ? @"Your notes. Tick one or tap it here and your Touchstone follows." : @"Send this to your Touchstone when you like it.";
  lv_refr_now(display);
  self.canvas.needsDisplay = YES;
  return YES;
}
- (void)showLayout:(NSString *)name { [self applyData:layoutData(name) name:name]; }
- (void)choose:(NSButton *)sender { [self showLayout:@[@"custom", @"founder", @"minimal"][sender.tag]]; }
- (void)rotate:(id)sender {
  self.portrait = !self.portrait;
  setOrientation(self.portrait);
  if (self.lastValid) renderLayout(self.lastValid, self.portrait);
  lv_refr_now(display);
  self.canvas.needsDisplay = YES;
}

- (NSString *)prepareDesign { // copy the starting design once, then leave it alone
  NSURL *folder = ownFolder(), *source = [NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:@"design"];
  NSFileManager *files = NSFileManager.defaultManager;
  [files createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:nil];
  for (NSString *name in @[@"screen.cjs",@"README.md",@"AGENTS.md",@"CLAUDE.md"]) {
    NSURL *from = [source URLByAppendingPathComponent:name], *to = [folder URLByAppendingPathComponent:name];
    // Guides follow the app. The design belongs to its owner.
    if (![name isEqual:@"screen.cjs"] && ![[NSData dataWithContentsOfURL:from] isEqual:[NSData dataWithContentsOfURL:to]]) [files removeItemAtURL:to error:nil];
    [files copyItemAtURL:from toURL:to error:nil];
  }
  self.customModified = [self customDate];
  return [folder URLByAppendingPathComponent:@"screen.cjs"].path;
}
- (void)editScreen:(id)sender {
  NSString *file = [self prepareDesign];
  [self showLayout:@"custom"];
  [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:file]]];
}
- (void)copy:(NSString *)text say:(NSString *)message {
  [NSPasteboard.generalPasteboard clearContents];
  [NSPasteboard.generalPasteboard setString:text forType:NSPasteboardTypeString];
  self.status.stringValue = message;
}
- (void)copyPrompt:(id)sender {
  NSString *file = [self prepareDesign];
  [self showLayout:@"custom"];
  [self copy:[NSString stringWithFormat:@"Redesign the screen of my Touchstone, a small 800x480 touch display on my desk. Read \"%@/AGENTS.md\" first and follow it, then edit only \"%@\". What I want: ",
    ownFolder().path,file] say:@"Copied. Paste it into Claude Code or Codex and add what you want."];
}
- (void)showGuide:(id)sender {
  [self prepareDesign];
  [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[ownFolder() URLByAppendingPathComponent:@"AGENTS.md"]]];
}
- (void)copyAgent:(NSMenuItem *)sender {
  NSString *path = NSBundle.mainBundle.executablePath;
  [self copy:sender.tag ? [NSString stringWithFormat:@"codex mcp add touchstone -- \"%@\" --mcp",path] :
    [NSString stringWithFormat:@"claude mcp add --scope user touchstone -- \"%@\" --mcp",path]
    say:@"Copied. Run it once in Terminal, then ask your agent to post to your Touchstone."];
}
- (void)connectDevice:(NSMenuItem *)sender { [self.window makeKeyAndOrderFront:nil]; self.connect(sender.tag==1); }
- (void)toggleLogin:(NSMenuItem *)sender {
  SMAppService *service = SMAppService.mainAppService;
  if (service.status==SMAppServiceStatusEnabled) [service unregisterAndReturnError:nil];
  else [service registerAndReturnError:nil];
}
- (BOOL)validateMenuItem:(NSMenuItem *)item {
  if (item.action==@selector(toggleLogin:)) item.state = SMAppService.mainAppService.status==SMAppServiceStatusEnabled;
  return YES;
}

// True while the window shows a design that draws notes.
- (BOOL)showsNotes {
  return [self.selected isEqual:@"custom"] && [self.lastValid
    rangeOfData:[@"toggle:design-" dataUsingEncoding:NSUTF8StringEncoding] options:0
          range:NSMakeRange(0,self.lastValid.length)].location != NSNotFound;
}
- (void)refreshNotesAfter:(NSTimeInterval)delay {
  [self.refreshTimer invalidate];
  __weak DeskController *weakSelf = self;
  self.refreshTimer = [NSTimer scheduledTimerWithTimeInterval:delay repeats:NO block:^(NSTimer *) { [weakSelf refreshNotes]; }];
}
- (void)refreshNotes {
  if (self.refreshing) { self.refreshAgain = YES; return; }
  self.refreshing = YES;
  self.refreshAgain = NO;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
    NSString *problem = nil;
    NSData *json = compileDesign(designFile(@"custom"),dataFolder(),nil,&problem);
    if (json) refreshDevice(json,dataFolder());
    dispatch_async(dispatch_get_main_queue(), ^{
      self.refreshing = NO;
      if ([self.selected isEqual:@"custom"] && json && ![json isEqual:self.lastValid]) [self applyData:json name:@"custom"];
      if (problem) self.status.stringValue = [@"Notes are saved, but screen.cjs has a problem: " stringByAppendingString:problem];
      if (self.refreshAgain) [self refreshNotes];
    });
  });
}
- (NSDate *)customDate {
  return [NSFileManager.defaultManager attributesOfItemAtPath:designFile(@"custom").path error:nil].fileModificationDate;
}
- (void)pollCustom {
  NSDate *modified = [self customDate];
  if (!modified || [modified isEqual:self.customModified]) return;
  self.customModified = modified;
  [self showLayout:@"custom"];
}
// Closing the window leaves notes flowing. Quit stops them.
- (BOOL)windowShouldClose:(NSWindow *)window { [window orderOut:nil]; return NO; }
- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)visible { [self.window makeKeyAndOrderFront:nil]; return YES; }
@end

#include "Agent.h"
#include "Connect.h"
#include "MCP.h"

static NSButton *deskButton(NSString *title, id target, SEL action, NSString *key) {
  NSButton *button = [NSButton buttonWithTitle:title target:target action:action];
  button.bezelStyle = NSBezelStyleRounded;
  button.keyEquivalent = key;
  button.keyEquivalentModifierMask = NSEventModifierFlagCommand;
  return button;
}
static NSStackView *buttonRow(NSArray *buttons, NSRect place, NSView *root) {
  NSStackView *row = [NSStackView stackViewWithViews:buttons];
  row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
  row.spacing = 8;
  row.frame = place;
  [root addSubview:row];
  return row;
}

static void startDisplay() {
  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return (uint32_t)(uint64_t)(NSProcessInfo.processInfo.systemUptime * 1000); });
  display = lv_display_create(800, 480);
  static uint16_t buffer[800 * 80];
  lv_display_set_buffers(display, buffer, nullptr, sizeof buffer, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(display, flushFrame);
  setOrientation(false);
}
static bool makeFolder(NSURL *folder) {
  return [NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions:@0700} error:nil];
}

static int runCommand(NSArray<NSString *> *words) {
  NSString *command = words[1];
  NSURL *folder = dataFolder();
  if ([command isEqual:@"--mcp"]) return runMCP(folder);
  if ([command isEqual:@"--check"]) {
    NSString *problem = nil;
    NSURL *file = words.count>2 ? [NSURL fileURLWithPath:words[2]] : designFile(@"custom");
    NSData *json = compileDesign(file,folder,nil,&problem);
    if (json && !encodeDesign(json,&problem)) json = nil;
    puts(json ? "This screen works." : problem.UTF8String);
    return json ? 0 : 1;
  }
  [NSApplication sharedApplication];
  startDisplay();
  if ([command isEqual:@"--picture"] && words.count>2) { // for the documentation
    NSDictionary *all = [NSJSONSerialization JSONObjectWithData:layoutData(words.count>3 ? words[3] : @"custom") options:0 error:nil];
    assert(renderLayout([NSJSONSerialization dataWithJSONObject:all options:0 error:nil],false));
    if (words.count>4) { activePage = words[4]; drawLayout(); }
    lv_refr_now(display);
    return [[frame representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:words[2] atomically:YES] ? 0 : 1;
  }
  if ([command isEqual:@"--test-connect"]) { // reads the network and password from standard input
    assert(getenv("TOUCHSTONE_CABLE"));
    std::string network, password;
    std::getline(std::cin,network);
    std::getline(std::cin,password);
    if (words.count>2) { // list, or add
      NSString *result = nil;
      if ([words[2] isEqual:@"add"]) result = addNetwork(@(network.c_str()),@(password.c_str()));
      else {
        Cable cable;
        NSUInteger inRange = 0;
        result = cable.open();
        for (NSString *name in result ? @[] : cable.networks(&inRange)) puts(name.UTF8String);
        if ([words[2] isEqual:@"suggest"]) printf("%lu in range\n",(unsigned long)inRange);
      }
      puts(result ? result.UTF8String : "Done");
      return result!=nil;
    }
    NSString *result = connectDevice(@(network.c_str()),@(password.c_str()),folder,^(NSString *stage) { puts(stage.UTF8String); });
    puts(result ? result.UTF8String : "Connected");
    return result!=nil;
  }
  if ([command isEqual:@"--picture-window"] && words.count>3) { // connect or add, for checking the layout
    NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    NSWindow *parent = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,600,500) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    ConnectSheet *sheet = [ConnectSheet new];
    [sheet showOn:parent adding:[words[3] isEqual:@"add"]];
    NSView *view = sheet.sheet.contentView;
    NSBitmapImageRep *image = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:image];
    return [[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:words[2] atomically:YES] ? 0 : 1;
  }
  if ([command isEqual:@"--test"]) { runTests(); return 0; }
  if ([command isEqual:@"--test-link"] || [command isEqual:@"--test-agent"]) { // drive these from tests, in a temporary folder
    assert(getenv("TOUCHSTONE_FOLDER") && makeFolder(folder));
    DeviceLink *link = [DeviceLink new];
    link.folder = folder;
    SlateAgent *host = [SlateAgent new];
    if ([command isEqual:@"--test-link"]) {
      link.tapped = ^(NSString *what) {
        NSURL *log = [folder URLByAppendingPathComponent:@"taps.txt"];
        NSString *old = [NSString stringWithContentsOfURL:log encoding:NSUTF8StringEncoding error:nil] ?: @"";
        [[old stringByAppendingFormat:@"%@\n",what] writeToURL:log atomically:YES encoding:NSUTF8StringEncoding error:nil];
      };
      assert([link start]);
    } else {
      assert(loadInbox([folder URLByAppendingPathComponent:@"inbox.json"]));
      DeskController *desk = [DeskController new];
      desk.publishButton = [NSButton new];
      [desk showLayout:@"founder"];
      assert([host start:folder controller:desk]);
      [NSTimer scheduledTimerWithTimeInterval:3 repeats:NO block:^(NSTimer *) { [host press:@"approve"]; }];
    }
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:30]];
    return 0;
  }
  fputs("Unknown option\n",stderr);
  return 2;
}

int main(int argc, const char **argv) {
  @autoreleasepool {
    signal(SIGPIPE,SIG_IGN);
    if (argc>1 && !strncmp(argv[1],"--",2)) return runCommand(NSProcessInfo.processInfo.arguments);
    [NSApplication sharedApplication];
    startDisplay();
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    static DeskController *controller = [DeskController new];
    static DeviceLink *link = [DeviceLink new];
    static ConnectSheet *connect = [ConnectSheet new];
    static SlateAgent *agent = [SlateAgent new];
    NSApp.delegate = controller;
    NSURL *folder = dataFolder();
    if (!makeFolder(folder) || !loadInbox([folder URLByAppendingPathComponent:@"inbox.json"])) inboxFile = nil;
    link.folder = connect.folder = folder;

    static SlateQuickPanel *capture = [[SlateQuickPanel alloc] initWithSubmit:^NSString *(NSString *input) {
      NSString *error = addCapture(input);
      if (error) return error;
      if (!controller.showsNotes) { activePage = @"home"; [controller showLayout:@"founder"]; }
      controller.status.stringValue = @"Saved.";
      return nil;
    }];
    DeskRoot *root = [[DeskRoot alloc] initWithFrame:NSMakeRect(0, 0, 832, 692)];
    root.wantsLayer = YES;
    root.layer.backgroundColor = [NSColor colorWithWhite:.12 alpha:1].CGColor;
    controller.canvas = [[DeskCanvas alloc] initWithFrame:NSMakeRect(16, 176, 800, 480)];
    [root addSubview:controller.canvas];
    controller.window = [[NSWindow alloc] initWithContentRect:root.bounds
      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
      backing:NSBackingStoreBuffered defer:NO];
    controller.window.title = @"Touchstone";
    controller.window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    controller.window.contentView = root;
    controller.window.releasedWhenClosed = NO;
    controller.window.delegate = controller;
    NSMutableArray *choices = [NSMutableArray array];
    for (NSString *title in @[@"My screen", @"Example", @"Minimal"]) {
      NSButton *button = deskButton(title, controller, @selector(choose:), [NSString stringWithFormat:@"%lu",choices.count+1]);
      button.tag = choices.count;
      button.buttonType = NSButtonTypePushOnPushOff;
      [choices addObject:button];
    }
    controller.layoutButtons = choices;
    controller.publishButton = deskButton(@"Send to Touchstone", controller, @selector(publish:), @"u");
    buttonRow([choices arrayByAddingObject:controller.publishButton], NSMakeRect(16, 10, 620, 30), root);
    buttonRow(@[deskButton([@"New note   " stringByAppendingString:capture.shortcutLabel], capture, @selector(showCapture:), @"d"),
      deskButton(@"Redesign with Claude…", controller, @selector(copyPrompt:), @"p"),
      deskButton(@"Edit my screen…", controller, @selector(editScreen:), @"e")], NSMakeRect(16, 46, 700, 30), root);
    // The first thing to do, and afterwards the first thing to know.
    static NSView *card = [[NSView alloc] initWithFrame:NSMakeRect(16, 90, 800, 72)];
    card.wantsLayer = YES;
    card.layer.cornerRadius = 14;
    [root addSubview:card];
    static NSTextField *headline = [NSTextField labelWithString:@""], *advice = [NSTextField labelWithString:@""];
    headline.frame = NSMakeRect(20, 37, 560, 24);
    headline.font = [NSFont systemFontOfSize:17 weight:NSFontWeightSemibold];
    advice.frame = NSMakeRect(20, 13, 560, 20);
    advice.font = [NSFont systemFontOfSize:13];
    static NSButton *join = deskButton(@"", controller, @selector(connectDevice:), @"k");
    join.controlSize = NSControlSizeLarge;
    join.frame = NSMakeRect(620, 18, 164, 36);
    for (NSView *part in @[headline, advice, join]) [card addSubview:part];
    static void (^showState)(BOOL) = ^(BOOL on) {
      BOOL plugged = findDevice()!=nil;
      headline.stringValue = on ? @"● Your Touchstone is connected" : @"Connect your Touchstone";
      advice.stringValue = on ? @"It’s on your Wi-Fi and gets your notes and screens from this Mac." :
        plugged ? @"Found it on the cable. Choose Connect to put it on your Wi-Fi." : @"Plug it into this Mac with its cable, then choose Connect.";
      join.title = on ? @"Change Wi-Fi…" : @"Connect";
      NSColor *ink = on ? NSColor.whiteColor : [NSColor colorWithSRGBRed:.063 green:.071 blue:.086 alpha:1];
      headline.textColor = on ? [NSColor colorWithSRGBRed:.816 green:.965 blue:.471 alpha:1] : ink;
      advice.textColor = [ink colorWithAlphaComponent:.8];
      join.bezelColor = on ? nil : ink;
      card.layer.backgroundColor = (on ? [NSColor colorWithWhite:.2 alpha:1] : [NSColor colorWithSRGBRed:.816 green:.965 blue:.471 alpha:1]).CGColor;
    };
    showState(NO);
    controller.status = [NSTextField labelWithString:@""];
    controller.status.frame = NSMakeRect(16, 666, 800, 18);
    controller.status.font = [NSFont systemFontOfSize:12];
    controller.status.textColor = NSColor.secondaryLabelColor;
    [root addSubview:controller.status];
    [controller.window center];

    NSMenu *bar = [NSMenu new];
    NSApp.mainMenu = bar;
    auto menu = ^NSMenu *(NSString *title) {
      NSMenu *list = [[NSMenu alloc] initWithTitle:title];
      [bar addItemWithTitle:title action:nil keyEquivalent:@""].submenu = list;
      return list;
    };
    auto add = ^NSMenuItem *(NSMenu *list, NSString *title, id target, SEL action, NSString *key) {
      NSMenuItem *item = [list addItemWithTitle:title action:action keyEquivalent:key];
      item.target = target;
      return item;
    };
    NSMenu *app = menu(@"Touchstone");
    add(app,@"Connect a Touchstone…",controller,@selector(connectDevice:),@"k");
    add(app,@"Add a Wi-Fi network to it…",controller,@selector(connectDevice:),@"").tag = 1;
    add(app,@"Open when I log in",controller,@selector(toggleLogin:),@"");
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:@"Quit Touchstone" action:@selector(terminate:) keyEquivalent:@"q"];
    NSMenu *edit = menu(@"Edit");
    for (NSArray *item in @[@[@"Cut",@"cut:",@"x"],@[@"Copy",@"copy:",@"c"],@[@"Paste",@"paste:",@"v"],@[@"Select All",@"selectAll:",@"a"]])
      [edit addItemWithTitle:item[0] action:NSSelectorFromString(item[1]) keyEquivalent:item[2]];
    NSMenu *screen = menu(@"Screen");
    add(screen,@"New note",capture,@selector(showCapture:),@"d");
    add(screen,@"Send to Touchstone",controller,@selector(publish:),@"u");
    add(screen,@"Redesign with Claude…",controller,@selector(copyPrompt:),@"p");
    add(screen,@"Edit my screen…",controller,@selector(editScreen:),@"e");
    NSMenu *agents = menu(@"Agents");
    add(agents,@"Copy the command for Claude Code",controller,@selector(copyAgent:),@"").tag = 0;
    add(agents,@"Copy the command for Codex",controller,@selector(copyAgent:),@"").tag = 1;
    [agents addItem:NSMenuItem.separatorItem];
    add(agents,@"Show the guide for agents",controller,@selector(showGuide:),@"");
    [menu(@"Window") addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];

    // Show what the device was last asked to show. A new owner starts with their own screen.
    if (const char *file = getenv("TOUCHSTONE_WINDOW_PICTURE")) dispatch_after(dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC*3/2),dispatch_get_main_queue(),^{
      if (getenv("TOUCHSTONE_AS_CONNECTED")) showState(YES);
      NSBitmapImageRep *image = [root bitmapImageRepForCachingDisplayInRect:root.bounds];
      [root cacheDisplayInRect:root.bounds toBitmapImageRep:image];
      [[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:@(file) atomically:YES];
      exit(0);
    });
    NSData *last = savedDesign(folder,@"layout.request") ?: savedDesign(folder,@"layout.applied");
    controller.customModified = [controller customDate];
    [controller showLayout:last.length==17 ? @"founder" : @"custom"];
    if (!controller.lastValid) [controller showLayout:@"founder"];

    static BOOL connected = NO;
    link.changed = ^(NSString *event) {
      BOOL on = [@[@"connected",@"delivered",@"layout_applied",@"layout_rejected"] containsObject:event];
      connected = on;
      showState(on);
      controller.window.title = on ? @"Touchstone · Connected" : [event isEqual:@"unavailable"] ?
        @"Touchstone · Another copy is running" : @"Touchstone · Looking for your device";
    };
    // What is tapped on the display counts the same as a click here.
    buttonPressed = ^(NSString *name) { [agent press:name]; };
    link.tapped = ^(NSString *what) {
      NSArray *parts = [what componentsSeparatedByString:@":"];
      NSUInteger note = noteIndex(parts[1]);
      if ([parts[0] isEqual:@"send"]) { buttonPressed(parts[1]); controller.status.stringValue = [@"Pressed on your Touchstone: " stringByAppendingString:parts[1]]; }
      else if (note==NSNotFound) return;
      else if ([parts[0] isEqual:@"go"]) setNow(note);
      else setDone(note,[parts[0] isEqual:@"set"]);
    };
    controller.connect = ^(BOOL adding) { [connect showOn:controller.window adding:adding]; };
    connect.began = ^{ [link start]; };
    connect.finished = ^{
      [controller showLayout:@"custom"];
      controller.status.stringValue = @"Connected. You can unplug it and put it anywhere with power.";
      [controller publish:nil];
    };
    [NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer *) {
      static Offer offer;
      if (!connected) showState(NO); // the cable may have come or gone
      if (controller.window.attachedSheet) return;
      if (offer.due(findDevice()!=nil,connected,pairKey(folder,false)!=nil,nowSeconds())) {
        [controller.window makeKeyAndOrderFront:nil];
        [connect showOn:controller.window adding:NO];
      }
    }];
    __block unsigned ticks = 0;
    [NSTimer scheduledTimerWithTimeInterval:1./60 repeats:YES block:^(NSTimer *) {
      if (++ticks % 15 == 0) { tickLayout(); [controller pollCustom]; }
      lv_timer_handler();
      if (dirty) { controller.canvas.needsDisplay = YES; dirty = false; }
    }];
    if (inboxFile) {
      stampInbox();
      inboxChanged = ^(bool closing) { [controller refreshNotesAfter:closing ? 5 : 0]; };
      // Ages are whole days, so they change once, at midnight or on waking after it.
      [NSNotificationCenter.defaultCenter addObserverForName:NSCalendarDayChangedNotification object:nil
        queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *) { [controller refreshNotesAfter:0]; }];
      [link start];
      [agent start:folder controller:controller];
      [controller refreshNotesAfter:0];
    } else controller.status.stringValue = @"Your notes file can’t be read, so nothing will be changed.";
    [controller prepareDesign]; // so an agent opened in ~/Touchstone finds its guide
    [controller.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    if (!pairKey(folder,false)) [connect showOn:controller.window adding:NO];
    [NSApp run];
  }
}
