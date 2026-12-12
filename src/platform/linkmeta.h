#ifndef BERRYREADER_PLATFORM_LINKMETA_H
#define BERRYREADER_PLATFORM_LINKMETA_H

// The link boxes of a rendered frame, carried in its meta map from the worker thread to the UI
// thread as a flat list (kLinkMetaFields numbers per box).

#include <QtCore/QVariant>
#include <QtCore/QVariantList>

#include <vector>

#include "core/linkhit.h"

const int kLinkMetaFields = 7;

inline QVariantList linkBoxesToMeta(const std::vector<berryreader::core::LinkBox> &boxes)
{
    QVariantList out;
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const berryreader::core::LinkBox &b = boxes[i];
        out << b.x << b.y << b.width << b.height
            << static_cast<qulonglong>(b.chapterIndex) << static_cast<qulonglong>(b.blockId)
            << static_cast<qulonglong>(b.codepointOffset);
    }
    return out;
}

inline std::vector<berryreader::core::LinkBox> linkBoxesFromMeta(const QVariantList &list)
{
    std::vector<berryreader::core::LinkBox> out;
    for (int i = 0; i + kLinkMetaFields <= list.size(); i += kLinkMetaFields) {
        berryreader::core::LinkBox b;
        b.x = list.at(i).toInt();
        b.y = list.at(i + 1).toInt();
        b.width = list.at(i + 2).toInt();
        b.height = list.at(i + 3).toInt();
        b.chapterIndex = static_cast<unsigned long>(list.at(i + 4).toULongLong());
        b.blockId = static_cast<unsigned long>(list.at(i + 5).toULongLong());
        b.codepointOffset = static_cast<unsigned long>(list.at(i + 6).toULongLong());
        out.push_back(b);
    }
    return out;
}

#endif
