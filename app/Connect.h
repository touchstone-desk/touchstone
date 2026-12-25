#pragma once
#import <CoreLocation/CoreLocation.h>
#import <CoreWLAN/CoreWLAN.h>
#import <IOKit/IOKitLib.h>
#import <IOKit/serial/IOSerialKeys.h>
#import <ServiceManagement/ServiceManagement.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <termios.h>

// The USB adapter inside every Touchstone. macOS already has its driver.
static NSString *findDevice() {
  if (getenv("TOUCHSTONE_CABLE")) return @(getenv("TOUCHSTONE_CABLE")); // a pretend device, in tests
  io_iterator_t found = 0;
  if (IOServiceGetMatchingServices(kIOMainPortDefault,IOServiceMatching(kIOSerialBSDServiceValue),&found)) return nil;
  NSString *path = nil;
  for (io_object_t port; (port=IOIteratorNext(found)); IOObjectRelease(port)) {
    auto parent = ^id(CFStringRef key) {
      return CFBridgingRelease(IORegistryEntrySearchCFProperty(port,kIOServicePlane,key,kCFAllocatorDefault,
        kIORegistryIterateRecursively|kIORegistryIterateParents));
    };
    if (!path && [parent(CFSTR("idVendor")) intValue]==0x1A86 && [parent(CFSTR("idProduct")) intValue]==0x7523)
      path = CFBridgingRelease(IORegistryEntryCreateCFProperty(port,CFSTR(kIOCalloutDeviceKey),kCFAllocatorDefault,0));
  }
  IOObjectRelease(found);
  return path;
}

// This Mac's address on the network the device will join. Wi-Fi first, then any other.
static NSString *macAddress() {
  NSString *wifi = CWWiFiClient.sharedWiFiClient.interface.interfaceName, *best = nil;
  struct ifaddrs *list = nullptr;
  if (getifaddrs(&list)) return nil;
  for (auto *i=list;i;i=i->ifa_next) {
    if (!i->ifa_addr || i->ifa_addr->sa_family!=AF_INET || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_RUNNING)) continue;
    NSString *name = @(i->ifa_name);
    if (![name hasPrefix:@"en"]) continue;
    char text[INET_ADDRSTRLEN];
    inet_ntop(AF_INET,&((struct sockaddr_in *)i->ifa_addr)->sin_addr,text,sizeof text);
    if ([@(text) hasPrefix:@"169.254."]) continue;
    if (!best || [name isEqual:wifi]) best = @(text);
  }
  freeifaddrs(list);
  return best;
}

// One conversation with a device over its cable. Passwords pass through and are never logged.
struct Cable {
  int port = -1;
  NSMutableData *buffer = [NSMutableData data];
  ~Cable() { if (port>=0) close(port); }

  NSString *open() { // nil when the device answered
    NSString *path = findDevice();
    if (!path) return @"Plug your Touchstone into this Mac with its cable.";
    port = ::open(path.fileSystemRepresentation,O_RDWR|O_NOCTTY|O_NONBLOCK);
    if (port<0 || ioctl(port,TIOCEXCL)<0) return @"Another app is using the cable. Close it and try again.";
    struct termios mode;
    tcgetattr(port,&mode);
    cfmakeraw(&mode);
    mode.c_cflag |= CLOCAL|CREAD;
    cfsetspeed(&mode,B115200);
    tcsetattr(port,TCSANOW,&mode);
    int lines = 0;
    ioctl(port,TIOCMSET,&lines); // leave the device running
    for (NSDate *limit=[NSDate dateWithTimeIntervalSinceNow:20];limit.timeIntervalSinceNow>0;) {
      send([@"ID?" dataUsingEncoding:NSASCIIStringEncoding]);
      for (NSString *line;(line=read(.3));) if ([line hasPrefix:@"SLATE ID "]) return nil;
    }
    return @"The cable is connected but the device didn’t answer. Unplug it, plug it back in and try again.";
  }
  NSString *read(NSTimeInterval wait) {
    NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:wait];
    for (;;) {
      NSRange end = [buffer rangeOfData:[NSData dataWithBytes:"\n" length:1] options:0 range:NSMakeRange(0,buffer.length)];
      if (end.location!=NSNotFound) {
        NSData *line = [buffer subdataWithRange:NSMakeRange(0,end.location)];
        [buffer replaceBytesInRange:NSMakeRange(0,NSMaxRange(end)) withBytes:nullptr length:0];
        NSString *text = [[NSString alloc] initWithData:line encoding:NSUTF8StringEncoding] ?: [[NSString alloc] initWithData:line encoding:NSISOLatin1StringEncoding];
        return [text stringByTrimmingCharactersInSet:NSCharacterSet.newlineCharacterSet];
      }
      if (limit.timeIntervalSinceNow<=0) return nil;
      char bytes[512];
      ssize_t n = ::read(port,bytes,sizeof bytes);
      if (n>0) [buffer appendBytes:bytes length:n];
      else usleep(20000);
      if (buffer.length>65536) [buffer setLength:0];
    }
  }
  bool send(NSData *line) {
    NSMutableData *packet = [NSMutableData dataWithBytes:"\n" length:1];
    [packet appendData:line];
    [packet appendBytes:"\n" length:1];
    const char *at = (const char *)packet.bytes;
    for (size_t left=packet.length;left;) {
      ssize_t n = write(port,at,left);
      if (n>0) { at += n; left -= n; }
      else if (errno==EAGAIN) usleep(5000);
      else return false;
    }
    return true;
  }
  bool send(NSDictionary *message) {
    NSData *json = [NSJSONSerialization dataWithJSONObject:message options:NSJSONWritingWithoutEscapingSlashes error:nil];
    return json.length<=510 && send(json);
  }
  // What this device is called, such as "Sam's Touchstone". Kept beside the notes.
  void learnName(NSURL *folder) {
    send([@"NAME?" dataUsingEncoding:NSASCIIStringEncoding]);
    for (NSDate *limit=[NSDate dateWithTimeIntervalSinceNow:2];limit.timeIntervalSinceNow>0;) {
      NSString *line = read(1);
      if ([line hasPrefix:@"SLATE PAIR "]) return; // an older device without a name
      if (![line hasPrefix:@"SLATE NAME "]) continue;
      NSString *name = plainText([line substringFromIndex:11]);
      if (name.length<=40) [name writeToURL:[folder URLByAppendingPathComponent:@"name.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
      return;
    }
  }
  // The networks it already knows, those in range first, and how many of them those are.
  NSArray<NSString *> *networks(NSUInteger *inRange = nullptr) {
    NSMutableArray *near = [NSMutableArray array], *others = [NSMutableArray array];
    send([@"NETWORKS?" dataUsingEncoding:NSASCIIStringEncoding]);
    for (NSDate *limit=[NSDate dateWithTimeIntervalSinceNow:9];limit.timeIntervalSinceNow>0;) {
      NSString *line = read(1);
      if ([line hasPrefix:@"SLATE NETWORK * "]) [near addObject:[line substringFromIndex:16]];
      if ([line hasPrefix:@"SLATE NETWORK - "]) [others addObject:[line substringFromIndex:16]];
      if ([line hasPrefix:@"SLATE NETWORKS "] || [line hasPrefix:@"SLATE PAIR "]) break; // the second is an older device
    }
    if (inRange) *inRange = near.count;
    return [near arrayByAddingObjectsFromArray:others];
  }
};

static NSString *checkNetwork(NSString *network, NSString *password) {
  NSUInteger size = [network dataUsingEncoding:NSUTF8StringEncoding].length;
  if (!size) return @"Choose your Wi-Fi from the list first, or type its name.";
  if (size>32) return @"A Wi-Fi name has at most 32 characters.";
  if (password.length && (password.length<8 || password.length>63)) return @"A Wi-Fi password has 8 to 63 characters.";
  return nil;
}

static NSString *addNetwork(NSString *network, NSString *password) {
  Cable cable;
  NSString *problem = checkNetwork(network,password) ?: cable.open();
  if (problem) return problem;
  if (!cable.send(@{@"cmd":@"wifi",@"ssid":network,@"password":password})) return @"That network name or password is too long.";
  for (NSDate *limit=[NSDate dateWithTimeIntervalSinceNow:5];limit.timeIntervalSinceNow>0;) {
    NSString *line = cable.read(1);
    if ([line isEqual:@"SLATE NETWORK OK"]) return nil;
    if ([line isEqual:@"SLATE NETWORK ERROR"]) return @"Your Touchstone can’t hold that network. It has room for five.";
  }
  return @"The device didn’t confirm. Unplug it, plug it back in and try again.";
}

// Hand over the Wi-Fi details and a private key through the cable. An empty password means the
// one the device already has for that network, or an open network.
static NSString *connectDevice(NSString *network, NSString *password, NSURL *folder, void (^progress)(NSString *)) {
  NSString *address = macAddress(), *key = pairKey(folder,true), *problem = checkNetwork(network,password);
  if (problem) return problem;
  if (!address) return @"Connect this Mac to your home network first.";
  if (!key) return @"Couldn’t save the private key on this Mac.";
  progress(@"Finding your Touchstone…");
  Cable cable;
  if ((problem=cable.open())) return problem;
  cable.learnName(folder);
  if (!cable.send(@{@"cmd":@"pair",@"ssid":network,@"password":password,@"host":address,@"key":key})) return @"That network name or password is too long.";
  progress(@"Sending your Wi-Fi details…");
  bool saved = false, joined = false, linked = false;
  for (NSDate *limit=[NSDate dateWithTimeIntervalSinceNow:60];limit.timeIntervalSinceNow>0;) {
    NSString *line = cable.read(1);
    if ([line hasPrefix:@"SLATE PAIR OK"]) { saved = true; progress([NSString stringWithFormat:@"Joining %@…",network]); }
    if ([line hasPrefix:@"SLATE PAIR E"] || [line hasPrefix:@"SLATE PAIR T"]) return @"The device didn’t accept those details. Check the name and password.";
    if (saved && [line isEqual:@"SLATE WIFI UP"]) { joined = true; progress(@"On your Wi-Fi. Finding this Mac…"); }
    if (saved && [line isEqual:@"SLATE LINK UP"]) { linked = true; progress(@"Connected. Sending your screen…"); }
    if (linked && [line hasPrefix:@"SLATE ACK "]) return nil;
  }
  return !saved ? @"The device didn’t confirm. Unplug it, plug it back in and try again." :
    !joined ? @"It couldn’t join that Wi-Fi. Check the password, and that the network offers 2.4 GHz." :
    @"It joined your Wi-Fi but couldn’t reach this Mac. If macOS asks, allow Touchstone to accept connections and use your local network.";
}

// Networks this Mac has joined before. Names only.
static NSArray<NSString *> *macNetworks() {
  NSTask *task = [NSTask new];
  task.executableURL = [NSURL fileURLWithPath:@"/usr/sbin/networksetup"];
  task.arguments = @[@"-listpreferredwirelessnetworks",CWWiFiClient.sharedWiFiClient.interface.interfaceName ?: @"en0"];
  NSPipe *pipe = [NSPipe pipe];
  task.standardOutput = pipe;
  task.standardError = NSFileHandle.fileHandleWithNullDevice;
  if (![task launchAndReturnError:nil]) return @[];
  NSString *text = [[NSString alloc] initWithData:[pipe.fileHandleForReading readDataToEndOfFile] encoding:NSUTF8StringEncoding];
  [task waitUntilExit];
  NSMutableArray *names = [NSMutableArray array];
  for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
    if (![line hasPrefix:@"\t"]) continue; // the heading
    NSString *name = [line stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    if (name.length && [name dataUsingEncoding:NSUTF8StringEncoding].length<=32) [names addObject:name];
  }
  return [names sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
}
// macOS shows its own dialog, and only the owner of this Mac can approve it.
static NSString *savedPassword(NSString *network) {
  NSTask *task = [NSTask new];
  task.executableURL = [NSURL fileURLWithPath:@"/usr/bin/security"];
  task.arguments = @[@"find-generic-password",@"-D",@"AirPort network password",@"-a",network,@"-w"];
  NSPipe *pipe = [NSPipe pipe];
  task.standardOutput = pipe;
  task.standardError = NSFileHandle.fileHandleWithNullDevice;
  if (![task launchAndReturnError:nil]) return nil;
  NSData *data = [pipe.fileHandleForReading readDataToEndOfFile];
  [task waitUntilExit];
  return task.terminationStatus ? nil : [[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] stringByTrimmingCharactersInSet:NSCharacterSet.newlineCharacterSet];
}

@interface ConnectSheet : NSObject <NSComboBoxDelegate, CLLocationManagerDelegate>
@property CLLocationManager *place;
@property NSArray<NSString *> *remembered;
@property NSString *withoutPassword;
@property NSWindow *sheet;
@property NSTextField *cable, *message;
@property NSComboBox *network;
@property NSArray<NSString *> *known;
@property NSSecureTextField *password;
@property NSButton *go, *login;
@property NSProgressIndicator *spinner;
@property NSTimer *watch;
@property NSURL *folder;
@property BOOL working, asked, adding;
@property(copy) void (^began)(void);
@property(copy) void (^finished)(void);
@end
@implementation ConnectSheet
- (NSTextField *)label:(NSString *)text at:(NSRect)frame size:(CGFloat)size dim:(BOOL)dim {
  NSTextField *label = [NSTextField wrappingLabelWithString:text];
  label.frame = frame;
  label.font = [NSFont systemFontOfSize:size weight:size>16 ? NSFontWeightSemibold : NSFontWeightRegular];
  if (dim) label.textColor = NSColor.secondaryLabelColor;
  [self.sheet.contentView addSubview:label];
  return label;
}
// adding: put another network on a device, without connecting it to this Mac.
- (void)showOn:(NSWindow *)window adding:(BOOL)adding {
  if (window.attachedSheet) return;
  self.adding = adding;
  self.asked = NO;
  self.known = @[];
  self.sheet = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,440,372) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
  self.sheet.releasedWhenClosed = NO;
  self.sheet.preventsApplicationTerminationWhenModal = NO; // or an update could not replace the app
  [self label:adding ? @"Add a Wi-Fi network" : @"Connect your Touchstone" at:NSMakeRect(28,318,384,28) size:20 dim:NO];
  self.cable = [self label:@"" at:NSMakeRect(28,280,384,34) size:13 dim:YES];
  [self label:@"Wi-Fi name" at:NSMakeRect(28,248,384,18) size:13 dim:NO];
  self.network = [[NSComboBox alloc] initWithFrame:NSMakeRect(28,220,386,26)];
  self.network.placeholderString = @"Choose a network or type its name";
  self.network.numberOfVisibleItems = 12;
  self.remembered = macNetworks();
  // macOS treats the name of the current Wi-Fi as a location, so it asks before telling.
  self.place = [CLLocationManager new];
  self.place.delegate = self;
  if (!adding && self.place.authorizationStatus==kCLAuthorizationStatusNotDetermined) [self.place requestWhenInUseAuthorization];
  [self label:@"Password (leave empty and this Mac fills it in)" at:NSMakeRect(28,190,384,18) size:13 dim:NO];
  self.password = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(28,162,384,26)];
  for (NSTextField *field in @[self.network,self.password]) { field.font = [NSFont systemFontOfSize:14]; field.delegate = self; [self.sheet.contentView addSubview:field]; }
  self.login = [NSButton checkboxWithTitle:@"Open Touchstone when I log in, so notes keep arriving" target:nil action:nil];
  self.login.frame = NSMakeRect(26,128,390,20);
  self.login.state = NSControlStateValueOn;
  self.login.hidden = adding;
  [self.sheet.contentView addSubview:self.login];
  self.message = [self label:adding ? @"Your Touchstone joins whichever network it knows and can find. Leave the password empty to use the one saved on this Mac; macOS asks you first." :
    @"macOS asks before it shares the saved password. It goes to your Touchstone through the cable and stays there." at:NSMakeRect(28,70,384,48) size:12 dim:YES];
  self.spinner = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(28,26,18,18)];
  self.spinner.style = NSProgressIndicatorStyleSpinning;
  self.spinner.controlSize = NSControlSizeSmall;
  self.spinner.displayedWhenStopped = NO;
  [self.sheet.contentView addSubview:self.spinner];
  [self offerNetworks];
  NSButton *later = [NSButton buttonWithTitle:adding ? @"Done" : @"Later" target:self action:@selector(close:)];
  later.frame = NSMakeRect(222,18,92,32);
  later.keyEquivalent = @"\e";
  self.go = [NSButton buttonWithTitle:adding ? @"Add" : @"Connect" target:self action:@selector(connect:)];
  self.go.frame = NSMakeRect(318,18,98,32);
  self.go.keyEquivalent = @"\r";
  for (NSButton *button in @[later,self.go]) { button.bezelStyle = NSBezelStyleRounded; [self.sheet.contentView addSubview:button]; }
  self.sheet.initialFirstResponder = self.network.stringValue.length ? self.password : self.network;
  __weak ConnectSheet *weakSelf = self;
  self.watch = [NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer *) { [weakSelf update]; }];
  [self update];
  [window beginSheet:self.sheet completionHandler:nil];
}
- (void)update {
  if (self.working) return;
  BOOL plugged = findDevice()!=nil;
  self.cable.stringValue = plugged ? @"✓ Found it on the cable." : @"Plug it into this Mac with the cable it came with.";
  self.cable.textColor = plugged ? NSColor.systemGreenColor : NSColor.secondaryLabelColor;
  self.go.enabled = plugged; // anything still missing is explained when it is pressed
  self.password.placeholderString = !self.adding && [self.known containsObject:self.network.stringValue] ? @"Your Touchstone already knows it" : @"Filled in by this Mac after you approve";
  if (!plugged) self.asked = NO;
  else if (!self.asked) [self askForNetworks];
}
// A device prepared for its owner may already know their Wi-Fi.
- (void)askForNetworks {
  self.asked = self.working = YES;
  self.cable.stringValue = @"Found it. Asking which networks it knows…";
  self.go.enabled = NO;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
    NSArray *known = @[];
    NSUInteger inRange = 0;
    { Cable cable; if (!cable.open()) { cable.learnName(self.folder); known = cable.networks(&inRange); } }
    dispatch_async(dispatch_get_main_queue(),^{
      self.working = NO;
      self.known = known;
      [self offerNetworks];
      if (!self.adding && !self.network.stringValue.length && inRange) self.network.stringValue = known[0]; // never one it cannot reach
      if (self.adding && known.count) self.message.stringValue = [@"Already on it: " stringByAppendingString:[known componentsJoinedByString:@", "]];
      [self update];
    });
  });
}
// This Mac's networks, with the one it is on already chosen.
- (void)offerNetworks {
  NSString *current = CWWiFiClient.sharedWiFiClient.interface.ssid;
  NSString *typed = self.network.stringValue;
  [self.network removeAllItems];
  [self.network addItemsWithObjectValues:networkChoices(current,self.known,self.remembered)];
  self.network.stringValue = typed.length || self.adding || !current ? typed : current;
}
- (void)locationManagerDidChangeAuthorization:(CLLocationManager *)manager {
  dispatch_async(dispatch_get_main_queue(),^{ if (self.sheet.visible) { [self offerNetworks]; [self update]; } });
}
- (void)controlTextDidChange:(NSNotification *)note { [self update]; }
- (void)comboBoxSelectionDidChange:(NSNotification *)note { dispatch_async(dispatch_get_main_queue(),^{ [self update]; }); }
- (void)close:(id)sender {
  if (self.working) return;
  [self.watch invalidate];
  [self.sheet.sheetParent endSheet:self.sheet];
}
- (void)add:(NSString *)network password:(NSString *)password {
  self.working = YES;
  self.go.enabled = NO;
  [self.spinner startAnimation:nil];
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
    NSString *use = password.length ? password : savedPassword(network);
    NSString *problem = use.length ? addNetwork(network,use) : @"No saved password was approved for that name. Type the password instead.";
    dispatch_async(dispatch_get_main_queue(),^{
      self.working = NO;
      [self.spinner stopAnimation:nil];
      self.message.stringValue = problem ?: [NSString stringWithFormat:@"✓ %@ is on your Touchstone. Add another, or choose Done.",network];
      if (!problem) self.password.stringValue = self.network.stringValue = @"";
      [self update];
    });
  });
}
- (void)connect:(id)sender {
  NSString *network = self.network.stringValue, *password = self.password.stringValue;
  NSString *wrong = checkNetwork(network,password);
  if (wrong) { self.message.stringValue = wrong; self.message.textColor = NSColor.systemOrangeColor; return; }
  self.message.textColor = NSColor.secondaryLabelColor;
  if (self.adding) { [self add:network password:password]; return; }
  self.working = YES;
  self.go.enabled = NO;
  [self.spinner startAnimation:nil];
  if (!pairKey(self.folder,true)) { self.message.stringValue = @"Couldn’t save the private key on this Mac."; self.working = NO; return; }
  if (self.began) self.began(); // start listening before the device calls
  bool ask = !password.length && ![self.known containsObject:network] && ![self.withoutPassword isEqual:network];
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
    NSString *use = ask ? savedPassword(network) : password;
    NSString *problem = nil;
    if (!use) {
      self.withoutPassword = network; // some networks really have none
      problem = @"No saved password was approved. Type it, or press Connect again if this network has none.";
    } else problem = connectDevice(network,use,self.folder,^(NSString *stage) {
      dispatch_async(dispatch_get_main_queue(),^{ self.message.stringValue = stage; });
    });
    dispatch_async(dispatch_get_main_queue(),^{
      self.working = NO;
      [self.spinner stopAnimation:nil];
      if (problem) { self.message.stringValue = problem; [self update]; return; }
      self.password.stringValue = @"";
      if (self.login.state==NSControlStateValueOn) [SMAppService.mainAppService registerAndReturnError:nil];
      [self close:nil];
      if (self.finished) self.finished();
    });
  });
}
@end
