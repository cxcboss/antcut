#include "mediaengine.h"

void MediaEngine::beginScrub() {
    if (scrubbing || durationMs() <= 0) return;
    resumeAfterScrub = playing();
    if (resumeAfterScrub) playPause();
    scrubTarget = positionMs();
    scrubbing = true;
}

void MediaEngine::scrubTo(qint64 position) {
    if (!scrubbing) {
        seek(position);
        return;
    }
    scrubTarget = qBound<qint64>(0, position, durationMs());
    updateScrubPosition(scrubTarget);
    if (durationMs() > 0) hoverPreview(qMin(scrubTarget, durationMs() - 1));
}

void MediaEngine::endScrub() {
    if (!scrubbing) return;
    scrubbing = false;
    commitScrubPosition(scrubTarget, resumeAfterScrub);
    scrubTarget = -1;
    resumeAfterScrub = false;
}
