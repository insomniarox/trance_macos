#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

struct PresetInfo {
    QString name;
    QString author;
    QString path;
    bool builtin = true;
    // A preset of the user's that stands in for a built-in of the same name.
    bool shadowsBuiltin = false;
    // A file that doesn't parse: listed, so it can be found, but never one
    // the changes land on.
    bool broken = false;
    // A file of the user's whose name another of theirs already has: listed
    // under its file name instead, so both can be shown, saved and deleted.
    bool duplicate = false;
    // Its colors' family and what it is made of, for the browser's filters:
    // see presets::colorFamily and presets::features.
    QString family;
    QStringList features;
};

// The presets on offer: those compiled into the binary and those in the
// user's own folder, which is the only place anything is ever written.
class Library {
public:
    explicit Library(const QString &userDirectory = {});

    void reload();
    const QList<PresetInfo> &presets() const { return m_presets; }
    int indexOf(const QString &name) const;
    // The preset a file is listed as, or -1 for one from elsewhere.
    int indexOfFile(const QString &path) const;
    QString userDirectory() const { return m_userDirectory; }

    QJsonObject load(int index, QString *error = nullptr) const;
    // A preset by name, or from a file when the argument is a path.
    QJsonObject find(const QString &nameOrPath, QString *error) const;
    static QJsonObject readFile(const QString &path, QString *error);

    // Writes the preset to the user's folder, atomically, and returns the
    // path; an empty string and a message when it can't.
    // `replacing` is the file this one takes the place of, if any, whose name
    // it may have.
    QString save(const QJsonObject &preset, QString *error, const QString &replacing = {});
    bool remove(const QString &name, QString *error);
    static QString slug(const QString &name);

    // The built-in visitors: small scenes that drop in over any preset.
    static QList<QJsonObject> visitors();

private:
    QString m_userDirectory;
    QList<PresetInfo> m_presets;
    // Each preset's place in the list, by its name with the case folded.
    QHash<QString, int> m_index;
};
