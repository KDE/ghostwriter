#ifndef AUTOSAVE_H
#define AUTOSAVE_H

#include <QObject>
#include <QScopedPointer>

#include "../textdocument.h"

namespace ghostwriter
{

class AutoSavePrivate;
class AutoSave
{
    Q_OBJECT

public:
    AutoSave();
    ~AutoSave();

    int saveInterval() const;
    void setSaveInterval(int seconds);

    void addDocument(TextDocument *document);
    void removeDocument(Document *document);

signals:
    void saveError(const QString &description, TextDocument *document);

public slots:
    void saveAll();

private:
    QScopedPointer<AutoSavePrivate *> d;
};

} // namespace ghostwriter

#endif // AUTOSAVE_H
