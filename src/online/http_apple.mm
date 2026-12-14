#import <Foundation/Foundation.h>

#include <string>

namespace online {

bool AppleHttpRequest(const std::string& method, const std::string& url, const std::string& body,
                      const std::string& bearerToken, std::string& outResponse, int& outStatusCode,
                      std::string& outError) {
  outResponse.clear();
  outStatusCode = 0;
  outError.clear();

  @autoreleasepool {
    NSString* nsUrl = [NSString stringWithUTF8String:url.c_str()];
    NSURL* target = nsUrl ? [NSURL URLWithString:nsUrl] : nil;
    if (!target) {
      outError = "Invalid URL";
      return false;
    }

    NSMutableURLRequest* req =
        [NSMutableURLRequest requestWithURL:target
                                cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                            timeoutInterval:8.0];
    NSString* nsMethod = [NSString stringWithUTF8String:method.c_str()];
    [req setHTTPMethod:(nsMethod && nsMethod.length > 0) ? nsMethod : @"GET"];
    [req setValue:@"LeagueSoccer/0.7.0" forHTTPHeaderField:@"User-Agent"];
    [req setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
    [req setValue:@"application/json" forHTTPHeaderField:@"Accept"];
    if (!bearerToken.empty()) {
      NSString* auth = [NSString stringWithFormat:@"Bearer %s", bearerToken.c_str()];
      [req setValue:auth forHTTPHeaderField:@"Authorization"];
    }
    if (!body.empty() || method == "POST" || method == "PATCH" || method == "PUT") {
      [req setHTTPBody:[NSData dataWithBytes:body.data() length:body.size()]];
    }

    __block int statusCopy = 0;
    __block std::string responseCopy;
    __block std::string errorCopy;

    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    NSURLSessionDataTask* task = [[NSURLSession sharedSession]
        dataTaskWithRequest:req
          completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
            if (error) {
              errorCopy = [[error localizedDescription] UTF8String] ?: "NSURLSession error";
            } else if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
              statusCopy = static_cast<int>([(NSHTTPURLResponse*)response statusCode]);
              if (data && data.length > 0) {
                responseCopy.assign(static_cast<const char*>(data.bytes),
                                    static_cast<size_t>(data.length));
              }
            }
            dispatch_semaphore_signal(sem);
          }];
    [task resume];
    dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, 9LL * NSEC_PER_SEC));

    outStatusCode = statusCopy;
    outResponse = std::move(responseCopy);
    outError = std::move(errorCopy);
    return outError.empty() && outStatusCode > 0;
  }
}

}  // namespace online
