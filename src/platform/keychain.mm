#include "keychain.h"
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <stdexcept>
namespace {
NSMutableDictionary *query(const QString &account) {
    return [@{
        (__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService : @"cn.jianjiyi.studio.provider",
        (__bridge id)kSecAttrAccount : account.toNSString()
    } mutableCopy];
}
void ensure(OSStatus status) {
    if (status != errSecSuccess && status != errSecItemNotFound)
        throw std::runtime_error("系统钥匙串无法完成操作");
}
} // namespace
QString Keys::read(const QString &account) {
    @autoreleasepool {
        auto q = query(account);
        q[(__bridge id)kSecReturnData] = @YES;
        CFTypeRef result = nullptr;
        auto s = SecItemCopyMatching((__bridge CFDictionaryRef)q, &result);
        ensure(s);
        if (!result)
            return {};
        NSData *d = CFBridgingRelease(result);
        return QString::fromUtf8((const char *)d.bytes, d.length);
    }
}
void Keys::write(const QString &account, const QString &v) {
    @autoreleasepool {
        auto q = query(account);
        NSData *d = [v.toNSString() dataUsingEncoding:NSUTF8StringEncoding];
        NSDictionary *attrs = @{(__bridge id)kSecValueData : d};
        auto s = SecItemUpdate((__bridge CFDictionaryRef)q, (__bridge CFDictionaryRef)attrs);
        if (s == errSecItemNotFound) {
            [q addEntriesFromDictionary:attrs];
            q[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly;
            s = SecItemAdd((__bridge CFDictionaryRef)q, nullptr);
        }
        ensure(s);
    }
}
void Keys::remove(const QString &account) {
    @autoreleasepool {
        ensure(SecItemDelete((__bridge CFDictionaryRef)query(account)));
    }
}
