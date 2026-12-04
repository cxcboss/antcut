#include "mediaengine.h"

void MediaEngine::beginScrub() {
    if (scrubActive || durationMs() <= 0) return;
    resumeAfterScrub = playing();
    scrubTarget = positionMs();
    scrubActive = true;
    if (resumeAfterScrub) playPause();
    emit scrubbingChanged();
}

void MediaEngine::scrubTo(qint64 position) {
    if (!scrubActive) {
        seek(position);
        return;
    }
    scrubTarget = qBound<qint64>(0, position, durationMs());
    updateScrubPosition(scrubTarget);
    if (durationMs() > 0) hoverPreview(qMin(scrubTarget, durationMs() - 1));
}

void MediaEngine::endScrub() {
    if (!scrubActive) return;
    scrubActive = false;
    commitScrubPosition(scrubTarget, resumeAfterScrub);
    scrubTarget = -1;
    resumeAfterScrub = false;
    emit scrubbingChanged();
}
