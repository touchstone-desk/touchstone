#pragma once
#import <JavaScriptCore/JavaScriptCore.h>

// Designs are JavaScript, run here with only the drawing calls and the owner's notes. They
// cannot open files, start programs or reach the network.
static NSData *compileDesign(NSURL *file, NSURL *folder, NSArray *commands, NSString **problem) {
  NSURL *library = [NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:@"design" isDirectory:YES];
  JSContext *js = [JSContext new];
  __block NSString *failure = nil;
  js.exceptionHandler = ^(JSContext *, JSValue *error) {
    if (!failure) failure = [NSString stringWithFormat:@"%@%@",error,
      [error[@"line"] isUndefined] ? @"" : [NSString stringWithFormat:@" (line %@)",error[@"line"]]];
  };
  NSURL *home = file.URLByDeletingLastPathComponent;
  // Only named .cjs files beside the design or in the app.
  js[@"__source"] = ^NSString *(NSString *name) {
    if ([name rangeOfString:@"^\\./[A-Za-z0-9_-]+\\.cjs$" options:NSRegularExpressionSearch].location==NSNotFound) return nil;
    name = [name substringFromIndex:2];
    for (NSURL *place in home ? @[home,library] : @[library]) {
      NSString *text = [NSString stringWithContentsOfURL:[place URLByAppendingPathComponent:name] encoding:NSUTF8StringEncoding error:nil];
      if (text) return text;
    }
    return nil;
  };
  js[@"touchstone"] = @{};
  js[@"touchstone"][@"inbox"] = ^NSDictionary *{
    NSURL *notes = [folder URLByAppendingPathComponent:@"inbox.json"];
    NSDate *saved = [NSFileManager.defaultManager attributesOfItemAtPath:notes.path error:nil].fileModificationDate;
    return @{@"text":[NSString stringWithContentsOfURL:notes encoding:NSUTF8StringEncoding error:nil] ?: @"",
             @"saved":@(1000*(saved ?: NSDate.date).timeIntervalSince1970)};
  };
  js[@"touchstone"][@"name"] = ^NSString *{
    NSString *name = [NSString stringWithContentsOfURL:[folder URLByAppendingPathComponent:@"name.txt"] encoding:NSUTF8StringEncoding error:nil];
    name = [name stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    return name.length ? plainText(name) : @"Touchstone";
  };
  js[@"touchstone"][@"fingerprint"] = ^NSString *(NSString *name) { return sha256(js[@"__source"] ? [js[@"__source"] callWithArguments:@[name]].toString : @""); };
  [js evaluateScript:@"var __ready={};function require(name){if(__ready[name])return __ready[name].exports;"
    "var text=__source(name);if(typeof text!=='string')throw Error('Cannot find '+name);"
    "var module=__ready[name]={exports:{}};new Function('module','exports','require','__filename',text)(module,module.exports,require,name);return module.exports}"];
  if (commands) js[@"__commands"] = commands;
  NSString *entry = file ? [NSString stringWithFormat:@"require('./%@')",file.lastPathComponent] : nil;
  JSValue *result = [js evaluateScript:commands ?
    @"JSON.stringify(require('./compile.cjs')(require('./commands.cjs')(__commands)))" :
    [NSString stringWithFormat:@"JSON.stringify(require('./compile.cjs')(%@))",entry]];
  if (failure || !result.isString) {
    if (problem) *problem = [failure ?: @"This design could not be drawn." stringByReplacingOccurrencesOfString:@"Error: " withString:@""];
    return nil;
  }
  return [result.toString dataUsingEncoding:NSUTF8StringEncoding];
}
