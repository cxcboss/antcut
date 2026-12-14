// Future source-only qualification against EXACT six previous sealed Mac
// helper synthetic JPEGs. No decoding/process run was performed here.
// Arguments: sample-0.jpg SHA sample-1.jpg SHA sample-2.jpg SHA
//            vfr-sample-0.jpg SHA vfr-sample-1.jpg SHA vfr-sample-2.jpg SHA
// Each expected SHA is from the prior independent retained helper response.
#include "selectedreviewobservation.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <iostream>
#include <stdexcept>
namespace O=SelectedReviewObservation;
static void check(bool ok,const char*msg){if(!ok)throw std::runtime_error(msg);}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        const auto args=app.arguments();check(args.size()==13,"six prior exact paths and independently pinned hashes required");
        const QStringList names{"sample-0.jpg","sample-1.jpg","sample-2.jpg","vfr-sample-0.jpg","vfr-sample-1.jpg","vfr-sample-2.jpg"};
        QSet<QString> seen;for(int i=0;i<6;++i){
            const auto path=args.at(1+i*2),expected=args.at(2+i*2);const QFileInfo info(path);
            check(info.fileName()==names.at(i)&&info.isFile()&&!info.isSymLink()&&info.canonicalFilePath()==path&&O::P::digest(expected)&&
                !seen.contains(path)&&info.size()>0&&info.size()<=O::P::maxJpeg,"exact bounded synthetic file");seen.insert(path);
            QFile f(path);check(f.open(QIODevice::ReadOnly),"read sealed fixture");const auto bytes=f.read(O::P::maxJpeg+1);f.close();
            check(bytes.size()==info.size()&&O::P::sha(bytes)==expected&&!O::cleanJpeg(bytes),"verified prior metadata-bearing raw JPEG");
            const auto raw=O::decodedIdentity(bytes);check(raw.has_value(),"canonical raw RGB decode");
            O::P::Point point;point.jpeg=bytes;point.jpegHash=expected;point.pixelHash=raw->rgbHash;point.dimensions=raw->dimensions;point.exact=true;
            bool declaredIcc=false;const auto coding=O::jpegRewrite(bytes,true,&declaredIcc);
            const auto rawManaged=O::decodedIdentity(bytes,true,declaredIcc),strippedManaged=O::decodedIdentity(coding,true);
            const auto sanitized=O::sanitizeCapture(point);
            const QJsonObject diagnostic{{"index",i},{"declaredIcc",declaredIcc},{"codingClean",O::cleanJpeg(coding)},
                {"rawManagedDecoded",rawManaged.has_value()},{"transportManagedDecoded",strippedManaged.has_value()},
                {"managedRawCanonical",rawManaged&&rawManaged->rgbHash==raw->rgbHash&&rawManaged->dimensions==raw->dimensions},
                {"managedTransportCanonical",strippedManaged&&strippedManaged->rgbHash==raw->rgbHash&&strippedManaged->dimensions==raw->dimensions},
                {"sanitizeReady",sanitized.has_value()}};
            std::cerr<<QJsonDocument(diagnostic).toJson(QJsonDocument::Compact).constData()<<'\n';
            check(sanitized.has_value()&&O::cleanJpeg(sanitized->bytes)&&sanitized->jpegHash!=expected,"strict metadata-free representation");
            const auto transport=O::decodedIdentity(sanitized->bytes);check(transport.has_value()&&transport->dimensions==raw->dimensions&&transport->rgbHash==raw->rgbHash,"independent exact canonical RGB/dimensions before/after");
            check(f.open(QIODevice::ReadOnly)&&f.read(O::P::maxJpeg+1)==bytes,"original sealed JPEG unchanged");
            const QJsonObject report{{"index",i},{"rawJpegHash",expected},{"transportJpegHash",sanitized->jpegHash},{"rgbHash",raw->rgbHash},
                {"width",raw->dimensions.width()},{"height",raw->dimensions.height()},{"rgbIdentical",true},{"managedPresentationIdentical",true},{"metadataFree",true},{"originalUnchanged",true}};
            std::cout<<QJsonDocument(report).toJson(QJsonDocument::Compact).constData()<<'\n';
        }
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
