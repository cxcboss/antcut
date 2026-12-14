#pragma once

// Test-side admission over actual byte-complete loopback POST bodies, not
// Endpoint::lastPlan/imageCount: the inherited HTTP sink is deliberately lossy.
namespace W62CRawWire {
inline QByteArray digest(const QByteArray &v) {
    return QCryptographicHash::hash(v,QCryptographicHash::Sha256).toHex();
}
inline bool keys(const QJsonObject &o,std::initializer_list<const char *> names) {
    if(o.size()!=qsizetype(names.size()))return false;
    for(const auto *k:names)if(!o.contains(QLatin1StringView(k)))return false;
    return true;
}
inline bool jsonSpace(char c) {return c==' '||c=='\t'||c=='\r'||c=='\n';}
// Qt JSON collapses repeated object keys. Scan strings/brackets after Qt has
// verified grammar; decode as real JSON strings to reject escaped duplicates.
inline bool uniqueKeys(const QByteArray &raw) {
    struct Frame {char container;QSet<QString> keys;};
    QList<Frame> stack;
    for(qsizetype i=0;i<raw.size();++i){
        const char c=raw.at(i);
        if(c=='{'||c=='[')stack.append(Frame{c,{}});
        else if(c=='}'||c==']'){
            if(stack.isEmpty())return false;
            stack.removeLast();
        }else if(c=='"'){
            const qsizetype start=i;
            for(++i;i<raw.size()&&raw.at(i)!='"';++i)if(raw.at(i)=='\\')++i;
            if(i>=raw.size())return false;
            qsizetype j=i+1;
            while(j<raw.size()&&jsonSpace(raw.at(j)))++j;
            if(j>=raw.size()||raw.at(j)!=':')continue;
            if(stack.isEmpty()||stack.last().container!='{')return false;
            const auto decoded=QJsonDocument::fromJson("["+raw.mid(start,i-start+1)+"]").array();
            if(decoded.size()!=1||!decoded.first().isString())return false;
            const auto k=decoded.first().toString();
            if(stack.last().keys.contains(k))return false;
            stack.last().keys.insert(k);
        }
    }
    return stack.isEmpty();
}
inline QJsonObject object(const QByteArray &raw) {
    QJsonParseError error;
    const auto d=QJsonDocument::fromJson(raw,&error);
    require(!raw.isEmpty()&&raw.size()<=256*1024&&error.error==QJsonParseError::NoError&&d.isObject()&&uniqueKeys(raw),
            "actual duplicate-free raw JSON object");
    return d.object();
}
inline QJsonValue userMessage(const QByteArray &raw,int post) {
    const auto o=object(raw);
    const bool visual=post==2||post==3;
    require(keys(o,{"messages","model","stream"})&&o.value("stream").isBool()&&o.value("stream")==false&&
            o.value("model").toString()==QLatin1StringView(visual?"image-model":"text-plan")&&o.value("messages").isArray(),
            "actual top-level model/messages/stream-only envelope");
    const auto messages=o.value("messages").toArray();
    require(messages.size()==2&&messages.first().isObject()&&messages.last().isObject(),"exactly two actual messages");
    const auto system=messages.first().toObject(),user=messages.last().toObject();
    require(keys(system,{"role","content"})&&keys(user,{"role","content"})&&system.value("role")=="system"&&
        user.value("role")=="user"&&system.value("content").isString(),
        "exact ordered system/user roles and no hidden message fields");
    // Independently presealed SHA256 of decoded system content from actual R5
    // (not an answer oracle, not outer field ordering or any dynamic alias).
    const char *systemSha=post==1?"42d53fadc22923001f11e3c7e2caa19f47194e1b62fab406f51fd161a005d321":
        visual?"201746881d52f63c1bfd60f1f36987f527af88001139113659988059cd1e3b04":
               "6dbdcf35fef8edbd7d58304b5302016c824e3c7a550db42098e20a66ea7c36f1";
    require(digest(system.value("content").toString().toUtf8())==systemSha,"same presealed system template/no injected data");
    const auto content=user.value("content");
    require(visual?content.isArray():content.isString(),"actual user content modality");
    return content;
}
inline bool clean(const QJsonValue &value,const QStringList &markers) {
    if(value.isString()){
        const auto s=value.toString();
        for(const auto &m:markers)if(!m.isEmpty()&&s.contains(m))return false;
    }else if(value.isObject()){
        const auto o=value.toObject();
        for(auto it=o.begin();it!=o.end();++it)
            if(!clean(QJsonValue(it.key()),markers)||!clean(it.value(),markers))return false;
    }else if(value.isArray()){
        for(const auto v:value.toArray())if(!clean(v,markers))return false;
    }
    return true;
}
inline bool fixedJpegEnvelope(const QByteArray &b) {
    if(b.size()<4||b.size()>65536||!b.startsWith("\xff\xd8")||!b.endsWith("\xff\xd9"))return false;
    // Real same-model R5/ImageIO-generated APP sections are allowed only as
    // exact frozen metadata, never arbitrary Payload/EXIF/comment fields.
    const QHash<int,QByteArray> allowedApp{
        {0xe0,"fd08fbd3243f516c5eddbc12dfce3099349a6824eaa1b00cb09e221d61f99009"},
        {0xe1,"e6c768ad42bd80485c68231d267e120f59b76aad0499634d58a7d134ebce59be"},
        {0xe2,"84488b5ac8b2c6da051239a692c3b2201977e15cb49940790cf059e769e14365"},
        {0xed,"56884d80a2b6ac06e1872100ac480d6b96a4972e17cc1fbf36e219bb15ae539d"}};
    QSet<int> app;
    const auto at=[&](qsizetype i){return quint8(b.at(i));};
    bool frame=false;
    qsizetype i=2;
    while(i+4<=b.size()){
        if(at(i++)!=0xff)return false;
        const auto marker=at(i++);
        const qsizetype n=qsizetype(at(i))*256+at(i+1);
        if(n<2||n>b.size()-i)return false;
        const auto payload=b.mid(i+2,n-2);
        i+=n;
        if(allowedApp.contains(marker)){
            if(app.contains(marker)||digest(payload)!=allowedApp.value(marker))return false;
            app.insert(marker);
        }else if(marker==0xc0){
            if(frame||payload.size()!=15||quint8(payload.at(0))!=8||quint8(payload.at(1))!=0||
               quint8(payload.at(2))!=90||quint8(payload.at(3))!=0||quint8(payload.at(4))!=160)return false;
            frame=true;
        }else if(marker==0xda){
            if(!frame||app.size()!=allowedApp.size()||payload.size()!=10||i>=b.size()-2)return false;
            for(;i<b.size();++i){
                if(at(i)!=0xff)continue;
                if(++i>=b.size())return false;
                const auto scan=at(i);
                if(scan==0xd9)return i==b.size()-1;
                if(scan!=0&&(scan<0xd0||scan>0xd7))return false;
            }
            return false;
        }else if(marker!=0xc4&&marker!=0xdb&&marker!=0xdd)return false;
    }
    return false;
}
struct Visual {QJsonArray frames;QList<QImage> images;QJsonArray imageHashes;};
inline Visual visual(const QJsonValue &user,const QStringList &markers) {
    const auto parts=user.toArray();
    require(parts.size()==4&&parts.first().isObject(),"a single typed text part plus exactly three actual JPEG parts");
    const auto t=parts.first().toObject();
    require(keys(t,{"type","text"})&&t.value("type")=="text"&&t.value("text").isString(),"actual visual text part, first only");
    const auto inner=object(t.value("text").toString().toUtf8());
    require(keys(inner,{"frames"})&&inner.value("frames").isArray()&&clean(inner,markers),"visual text carries scoped frame-clock only");
    Visual out;
    out.frames=inner.value("frames").toArray();
    require(out.frames.size()==3,"exact frame/part count");
    static const QString prefix=QStringLiteral("data:image/jpeg;base64,");
    for(int i=0;i<3;++i){
        const auto f=out.frames.at(i).toObject(),p=parts.at(i+1).toObject(),uri=p.value("image_url").toObject();
        require(keys(f,{"frameId","startMs","sampleMs","endMs"})&&f.value("frameId")==QStringLiteral("f%1").arg(i)&&
               f.value("startMs")==i*2000&&f.value("sampleMs")==i*2000+1000&&f.value("endMs")==i*2000+2000,
               "unique ordered bound source frame IDs and exact synthetic midpoint/half-open clock");
        require(keys(p,{"type","image_url"})&&p.value("type")=="image_url"&&p.value("image_url").isObject()&&
                keys(uri,{"url","detail"})&&uri.value("detail")=="auto"&&uri.value("url").isString(),"strict image part only");
        const auto url=uri.value("url").toString();
        require(url.startsWith(prefix,Qt::CaseSensitive)&&url.size()<=prefix.size()+87500,"canonical JPEG data URI prefix");
        const auto body=url.mid(prefix.size());
        const auto base=body.toLatin1();
        const auto b=QByteArray::fromBase64(base,QByteArray::AbortOnBase64DecodingErrors);
        require(QString::fromLatin1(base)==body&&b.toBase64()==base&&fixedJpegEnvelope(b),"canonical base64 and bounded complete native JPEG");
        const auto image=QImage::fromData(b,"JPEG");
        require(!image.isNull()&&image.size()==QSize(160,90),"independent decode of actual JPEG bytes");
        out.images.append(image);out.imageHashes.append(QString::fromLatin1(digest(b)));
    }
    return out;
}
inline bool pictureOnlyPlanner(const QJsonObject &p,const QSet<QString> &measuredScenes) {
    if(!keys(p,{"dispatch","goal","slotPolicy","slots","taste","totalMs","unobservedTime","version","videos","writeAuthority"})||
       p.value("goal")!="prefer coherent visual sequence"||p.value("taste")!="neutral"||p.value("unobservedTime")!="unknown"||
       p.value("totalMs")!=5000||p.value("version")!=1||p.value("writeAuthority")!=false||
       !p.value("slots").isArray()||!p.value("videos").isArray())return false;
    static const QRegularExpression dispatchPattern(QStringLiteral("^d[0-9a-f]{32}$"));
    const auto dispatch=p.value("dispatch").toString();
    if(!dispatchPattern.match(dispatch).hasMatch())return false;
    const auto policy=p.value("slotPolicy").toObject();
    if(!keys(policy,{"max","min","minDurationMs"})||policy.value("max")!=2||policy.value("min")!=1||policy.value("minDurationMs")!=250)return false;
    const auto videos=p.value("videos").toArray(),slotRows=p.value("slots").toArray();
    if(videos.size()!=2||slotRows.size()!=2)return false;
    QSet<QString> seen;
    QSet<QString> expected{dispatch+"_v0",dispatch+"_v1"};
    for(int i=0;i<2;++i){
        const auto slot=slotRows.at(i).toObject();
        if(!keys(slot,{"slot","sources"})||slot.value("slot")!=dispatch+QStringLiteral("_s%1").arg(i)||!slot.value("sources").isArray())return false;
        const auto sourceChoices=slot.value("sources").toArray();
        if(sourceChoices.size()!=2||QSet<QString>{sourceChoices.at(0).toString(),sourceChoices.at(1).toString()}!=expected)return false;
        const auto v=videos.at(i).toObject();
        const auto source=dispatch+QStringLiteral("_v%1").arg(i);
        if(!keys(v,{"source","ranges","observations"})||v.value("source")!=source||!v.value("ranges").isArray()||!v.value("observations").isArray())return false;
        const auto ranges=v.value("ranges").toArray(),obs=v.value("observations").toArray();
        if(ranges.size()!=1||obs.size()!=3)return false;
        const auto span=ranges.first().toObject();
        if(!keys(span,{"startMs","endMs"})||span.value("startMs")!=0||span.value("endMs")!=6000)return false;
        QString measured;
        for(int j=0;j<3;++j){
            const auto o=obs.at(j).toObject(),sem=o.value("semantic").toObject(),stamp=sem.value("timestamp").toObject();
            const auto at=j*2000+1000;
            const auto scene=sem.value("scene").toString();
            if(!keys(o,{"observation","kind","origin","coverage","sampleMs","semantic"})||
                o.value("observation")!=source+QStringLiteral("_o%1").arg(j)||o.value("sampleMs")!=at||
                o.value("kind")!="visual_sample"||o.value("origin")!="provider_frame_observation"||
                o.value("coverage")!="sample_point_only"||!keys(sem,{"scene","events","visibleText","timestamp"})||
                !measuredScenes.contains(scene)||(!measured.isEmpty()&&measured!=scene)||
                sem.value("events")!=QJsonArray{"stationary view"}||sem.value("visibleText")!=QJsonArray{}||
                !keys(stamp,{"epoch","pts","status","timeBaseNumerator","timeBaseDenominator"})||stamp.value("epoch")!=0||
                stamp.value("status")!="exact")return false;
            const auto pts=stamp.value("pts").toInteger(-1),num=stamp.value("timeBaseNumerator").toInteger(-1),den=stamp.value("timeBaseDenominator").toInteger(-1);
            if(pts<0||pts>60000000||num<1||num>100000||den<1||den>10000000||pts*num*1000!=qint64(at)*den)return false;
            measured=scene;
        }
        if(seen.contains(measured))return false;
        seen.insert(measured);
    }
    return seen==measuredScenes;
}
}
