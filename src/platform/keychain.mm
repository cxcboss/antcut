#include "keychain.h"
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <QMutex>
#include <stdexcept>
namespace {
QMutex keychainMutex;

NSMutableDictionary *query(const QString &account) {
    return [@{
        (__bridge id)kSecClass : (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService : @"cn.jianjiyi.studio.provider",
        (__bridge id)kSecAttrAccount : account.toNSString()
    } mutableCopy];
}
void ensure(OSStatus status) {
    if (status == errSecInteractionNotAllowed || status == errSecAuthFailed || status == errSecUserCanceled)
        throw std::runtime_error("模型密钥需要钥匙串授权。请在「模型设置」编辑该连接并点击「测试连接」。");
    if (status != errSecSuccess && status != errSecItemNotFound)
        throw std::runtime_error("系统钥匙串无法完成操作");
}

// Existing credentials use the file-based keychain. LAContext's silent mode only applies
// to the data protection keychain. Serialize and restore the legacy process setting.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
OSStatus copySecret(CFDictionaryRef query, CFTypeRef *result, bool allowInteraction) {
    if (allowInteraction)
        return SecItemCopyMatching(query, result);
    Boolean interactionEnabled = false;
    auto status = SecKeychainGetUserInteractionAllowed(&interactionEnabled);
    if (status != errSecSuccess)
        return status;
    if (interactionEnabled) {
        status = SecKeychainSetUserInteractionAllowed(false);
        if (status != errSecSuccess)
            return status;
    }
    status = SecItemCopyMatching(query, result);
    if (interactionEnabled)
        SecKeychainSetUserInteractionAllowed(true);
    return status;
}
#pragma clang diagnostic pop
} // namespace
QString Keys::read(const QString &account, bool allowInteraction) {
    QMutexLocker lock(&keychainMutex);
    @autoreleasepool {
        auto q = query(account);
        q[(__bridge id)kSecReturnData] = @YES;
        CFTypeRef result = nullptr;
        auto s = copySecret((__bridge CFDictionaryRef)q, &result, allowInteraction);
        ensure(s);
        if (!result)
            return {};
        NSData *d = CFBridgingRelease(result);
        return QString::fromUtf8((const char *)d.bytes, d.length);
    }
}
void Keys::write(const QString &account, const QString &v) {
    QMutexLocker lock(&keychainMutex);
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
    QMutexLocker lock(&keychainMutex);
    @autoreleasepool {
        ensure(SecItemDelete((__bridge CFDictionaryRef)query(account)));
    }
}
