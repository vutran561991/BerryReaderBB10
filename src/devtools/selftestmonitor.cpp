// Debug-only native diagnostics monitor of the developer tools page. Pulled
// on demand by the page (no timer, no polling), so a static reader costs nothing.
#include "selftest.h"

#include "platform/perfprobe.h"

QString SelfTest::nativeDiagnostics() const
{
    if (!m_perfProbe) {
        return QString();
    }
    const std::vector<berryreader::core::DiagLine> lines = m_perfProbe->nativeDiagnosticLines();
    QStringList text;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        text << QString::fromLatin1(lines[i].name.c_str()) + " " +
                    QString::fromLatin1(lines[i].text.c_str());
    }
    return text.join("\n");
}

void SelfTest::resetNativeDiagnostics()
{
    if (m_perfProbe) {
        m_perfProbe->resetNativeDiagnostics();
    }
}
