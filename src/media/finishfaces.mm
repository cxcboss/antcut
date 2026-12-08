#include <QImage>
#include <QList>
#include <QRectF>
#import <Vision/Vision.h>

QList<QRectF> finishFaceRects(const QImage &frame) {
    @autoreleasepool {
        QList<QRectF> boxes;
        CGImageRef image = frame.toCGImage();
        if (!image) return boxes;
        VNDetectFaceRectanglesRequest *request = [[VNDetectFaceRectanglesRequest alloc] init];
        VNImageRequestHandler *handler = [[VNImageRequestHandler alloc] initWithCGImage:image options:@{}];
        if ([handler performRequests:@[ request ] error:nil]) {
            for (VNFaceObservation *face in request.results) {
                if (face.confidence < .55) continue;
                const auto r = face.boundingBox;
                boxes.append(QRectF(r.origin.x, 1. - CGRectGetMaxY(r), r.size.width, r.size.height));
            }
        }
        CGImageRelease(image);
        return boxes;
    }
}
