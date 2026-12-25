#pragma once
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

// Hand over the Wi-Fi details and a private key through the cable. Nothing is logged.
static NSString *connectDevice(NSString *network, NSString *password, NSURL *folder, void (^progress)(NSString *)) {
  NSString *path = findDevice(), *address = macAddress(), *key = pairKey(folder,true);
  if (!path) return @"Plug your Touchstone into this Mac with its cable.";
  if (!address) return @"Connect this Mac to your home network first.";
  if (!key) return @"Couldn’t save the private key on this Mac.";
  int fd = open(path.fileSystemRepresentation,O_RDWR|O_NOCTTY|O_NONBLOCK);
  if (fd<0 || ioctl(fd,TIOCEXCL)<0) {
    if (fd>=0) close(fd);
    return @"Another app is using the cable. Close it and try again.";
  }
  struct termios mode;
  tcgetattr(fd,&mode);
  cfmakeraw(&mode);
  mode.c_cflag |= CLOCAL|CREAD;
  cfsetspeed(&mode,B115200);
  tcsetattr(fd,TCSANOW,&mode);
  int lines = 0;
  ioctl(fd,TIOCMSET,&lines); // leave the device running

  __block NSMutableData *buffer = [NSMutableData data];
  auto readLine = ^NSString *(NSTimeInterval wait) {
    NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:wait];
    for (;;) {
      NSRange end = [buffer rangeOfData:[NSData dataWithBytes:"\n" length:1] options:0 range:NSMakeRange(0,buffer.length)];
      if (end.location!=NSNotFound) {
        NSString *line = [[NSString alloc] initWithData:[buffer subdataWithRange:NSMakeRange(0,end.location)] encoding:NSISOLatin1StringEncoding];
        [buffer replaceBytesInRange:NSMakeRange(0,NSMaxRange(end)) withBytes:nullptr length:0];
        return [line stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
      }
      if (limit.timeIntervalSinceNow<=0) return nil;
      char bytes[512];
      ssize_t n = read(fd,bytes,sizeof bytes);
      if (n>0) [buffer appendBytes:bytes length:n];
      else usleep(20000);
      if (buffer.length>65536) [buffer setLength:0];
    }
  };
  auto send = ^bool(NSData *data) {
    const char *at = (const char *)data.bytes;
    for (size_t left=data.length;left;) {
      ssize_t n = write(fd,at,left);
      if (n>0) { at += n; left -= n; }
      else if (errno==EAGAIN) usleep(5000);
      else return false;
    }
    return true;
  };
  NSString *problem = nil;
  progress(@"Finding your Touchstone…");
  bool answered = false;
  for (NSDate *limit=[NSDate dateWithTimeIntervalSinceNow:20];!answered && limit.timeIntervalSinceNow>0;) {
    send([@"\nID?\n" dataUsingEncoding:NSASCIIStringEncoding]);
    for (NSString *line;(line=readLine(.3));) if ([line hasPrefix:@"SLATE ID "]) { answered = true; break; }
  }
  if (!answered) problem = @"The cable is connected but the device didn’t answer. Unplug it, plug it back in and try again.";
  if (!problem) {
    NSData *json = [NSJSONSerialization dataWithJSONObject:@{@"cmd":@"pair",@"ssid":network,@"password":password,@"host":address,@"key":key}
      options:NSJSONWritingWithoutEscapingSlashes error:nil];
    if (json.length>510) problem = @"That network name or password is too long.";
    else {
      NSMutableData *packet = [json mutableCopy];
      [packet appendBytes:"\n" length:1];
      send(packet);
      progress(@"Sending your Wi-Fi details…");
      bool saved = false, joined = false, linked = false;
      for (NSDate *limit=[NSDate dateWithTimeIntervalSinceNow:60];limit.timeIntervalSinceNow>0;) {
        NSString *line = readLine(1);
        if ([line hasPrefix:@"SLATE PAIR OK"]) { saved = true; progress([NSString stringWithFormat:@"Joining %@…",network]); }
        if ([line hasPrefix:@"SLATE PAIR E"] || [line hasPrefix:@"SLATE PAIR T"]) { problem = @"The device didn’t accept those details. Check the name and password."; break; }
        if (saved && [line isEqual:@"SLATE WIFI UP"]) { joined = true; progress(@"On your Wi-Fi. Finding this Mac…"); }
        if (saved && [line isEqual:@"SLATE LINK UP"]) { linked = true; progress(@"Connected. Sending your screen…"); }
        if (linked && [line hasPrefix:@"SLATE ACK "]) { close(fd); return nil; }
      }
      if (!problem) problem = !saved ? @"The device didn’t confirm. Unplug it, plug it back in and try again." :
        !joined ? @"It couldn’t join that Wi-Fi. Check the password, and that the network offers 2.4 GHz." :
        @"It joined your Wi-Fi but couldn’t reach this Mac. If macOS asks, allow Touchstone to accept connections and use your local network.";
    }
  }
  close(fd);
  return problem;
}

@interface ConnectSheet : NSObject <NSTextFieldDelegate>
@property NSWindow *sheet;
@property NSTextField *cable, *network, *message;
@property NSSecureTextField *password;
@property NSButton *go, *login;
@property NSProgressIndicator *spinner;
@property NSTimer *watch;
@property NSURL *folder;
@property BOOL working;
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
- (void)showOn:(NSWindow *)window {
  if (window.attachedSheet) return;
  self.sheet = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,440,372) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
  self.sheet.releasedWhenClosed = NO;
  [self label:@"Connect your Touchstone" at:NSMakeRect(28,318,384,28) size:20 dim:NO];
  self.cable = [self label:@"" at:NSMakeRect(28,280,384,34) size:13 dim:YES];
  [self label:@"Wi-Fi name" at:NSMakeRect(28,248,384,18) size:13 dim:NO];
  self.network = [[NSTextField alloc] initWithFrame:NSMakeRect(28,220,384,26)];
  self.network.stringValue = CWWiFiClient.sharedWiFiClient.interface.ssid ?: @"";
  self.network.placeholderString = @"The network this Mac is on";
  [self label:@"Wi-Fi password" at:NSMakeRect(28,190,384,18) size:13 dim:NO];
  self.password = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(28,162,384,26)];
  for (NSTextField *field in @[self.network,self.password]) { field.font = [NSFont systemFontOfSize:14]; field.delegate = self; [self.sheet.contentView addSubview:field]; }
  self.login = [NSButton checkboxWithTitle:@"Open Touchstone when I log in, so notes keep arriving" target:nil action:nil];
  self.login.frame = NSMakeRect(26,128,390,20);
  self.login.state = NSControlStateValueOn;
  [self.sheet.contentView addSubview:self.login];
  self.message = [self label:@"The password goes to your Touchstone through the cable. It stays on that device." at:NSMakeRect(28,70,384,48) size:12 dim:YES];
  self.spinner = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(28,26,18,18)];
  self.spinner.style = NSProgressIndicatorStyleSpinning;
  self.spinner.controlSize = NSControlSizeSmall;
  self.spinner.displayedWhenStopped = NO;
  [self.sheet.contentView addSubview:self.spinner];
  NSButton *later = [NSButton buttonWithTitle:@"Later" target:self action:@selector(close:)];
  later.frame = NSMakeRect(222,18,92,32);
  later.keyEquivalent = @"\e";
  self.go = [NSButton buttonWithTitle:@"Connect" target:self action:@selector(connect:)];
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
  self.go.enabled = plugged && self.network.stringValue.length;
}
- (void)controlTextDidChange:(NSNotification *)note { [self update]; }
- (void)close:(id)sender {
  if (self.working) return;
  [self.watch invalidate];
  [self.sheet.sheetParent endSheet:self.sheet];
}
- (void)connect:(id)sender {
  NSString *network = self.network.stringValue, *password = self.password.stringValue;
  if ([network dataUsingEncoding:NSUTF8StringEncoding].length>32) { self.message.stringValue = @"A Wi-Fi name has at most 32 characters."; return; }
  if (password.length && (password.length<8 || password.length>63)) { self.message.stringValue = @"A Wi-Fi password has 8 to 63 characters."; return; }
  self.working = YES;
  self.go.enabled = NO;
  [self.spinner startAnimation:nil];
  if (!pairKey(self.folder,true)) { self.message.stringValue = @"Couldn’t save the private key on this Mac."; self.working = NO; return; }
  if (self.began) self.began(); // start listening before the device calls
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
    NSString *problem = connectDevice(network,password,self.folder,^(NSString *stage) {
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
