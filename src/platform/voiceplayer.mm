#include "voiceplayer.h"
#import <AVFAudio/AVFAudio.h>

@interface AntAuditionDelegate : NSObject <AVAudioPlayerDelegate>
@property(nonatomic, copy) void (^completed)(AVAudioPlayer *, NSError *);
@end

@implementation AntAuditionDelegate
- (void)audioPlayerDidFinishPlaying:(AVAudioPlayer *)player successfully:(BOOL)success {
    if (self.completed)
        self.completed(player, success ? nil : [NSError errorWithDomain:NSOSStatusErrorDomain code:-1 userInfo:nil]);
}
- (void)audioPlayerDecodeErrorDidOccur:(AVAudioPlayer *)player error:(NSError *)error {
    if (self.completed)
        self.completed(player, error);
}
@end

struct VoicePlayer::State {
    AVAudioPlayer *player = nil;
    AntAuditionDelegate *delegate = [[AntAuditionDelegate alloc] init];
};

VoicePlayer::VoicePlayer(QObject *parent) : QObject(parent), state(std::make_unique<State>()) {
    state->delegate.completed = ^(AVAudioPlayer *player, NSError *error) {
        if (state->player != player)
            return;
        stop();
        emit finished(error ? QString::fromNSString(error.localizedDescription) : QString());
    };
}
VoicePlayer::~VoicePlayer() {
    state->delegate.completed = nil;
    stop();
}
QString VoicePlayer::play(const QString &path) {
    stop();
    NSError *error = nil;
    state->player = [[AVAudioPlayer alloc] initWithContentsOfURL:[NSURL fileURLWithPath:path.toNSString()]
                                                          error:&error];
    if (!state->player)
        return error ? QString::fromNSString(error.localizedDescription) : QStringLiteral("无法读取试听音频");
    state->player.delegate = state->delegate;
    if ([state->player play])
        return {};
    stop();
    return QStringLiteral("无法播放试听音频");
}
void VoicePlayer::stop() {
    state->player.delegate = nil;
    [state->player stop];
    state->player = nil;
}
