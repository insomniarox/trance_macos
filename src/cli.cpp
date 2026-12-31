#include "cli.h"

#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QPainter>
#include <QProcess>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>

#include "audio.h"
#include "audiocapture.h"
#include "engine.h"
#include "expr.h"
#include "library.h"
#include "preset.h"
#include "remote.h"
#include "requirements.h"
#include "rotation.h"
#include "theme.h"

namespace {

void print(FILE *stream, const QString &text) { fprintf(stream, "%s\n", qPrintable(text)); }
void print(const QJsonObject &object) { fprintf(stdout, "%s", QJsonDocument(object).toJson().constData()); }
int fail(const QString &message) {
    print(stderr, message);
    return 1;
}

struct Command {
    Command(const QString &name, const QString &description) {
        parser.setApplicationDescription(description);
        parser.addHelpOption();
        m_name = name;
    }
    // An argument, or as many as `most` of them, by place.
    void takes(const QString &name, const QString &about, const QString &syntax = {}, int most = 1) {
        parser.addPositionalArgument(name, about, syntax);
        m_takes = most;
    }
    void json() { parser.addOption({"json", "Print the result as JSON."}); }
    void process(const QStringList &arguments) {
        // Drop the command word, so the parser sees "trance <name>" as the program.
        QStringList rest = arguments;
        rest[0] = rest[0] + " " + m_name;
        rest.removeAt(1);
        // Qt's usage line has only the program's name in it, not the command.
        if (parser.parse(rest) && parser.isSet("help")) {
            const QString program = QCoreApplication::arguments().constFirst();
            print(stdout, parser.helpText().replace("Usage: " + program, "Usage: trance " + m_name).trimmed());
            std::exit(0);
        }
        parser.process(rest);
        // A name with spaces and no quotes would come down to its first word.
        if (const QStringList extra = parser.positionalArguments().mid(m_takes); !extra.isEmpty()) {
            fail("Too many words for trance " + m_name + ": '" + extra.join(' ') +
                 "'. Put a name with spaces in quotes.");
            std::exit(1);
        }
    }
    QString argument(int index) const { return parser.positionalArguments().value(index); }
    QCommandLineParser parser;

private:
    QString m_name;
    int m_takes = 0;
};

// An OpenGL context with no window, for rendering to an image.
struct Headless {
    QOpenGLContext context;
    QOffscreenSurface surface;
    bool create() {
        QSurfaceFormat format;
        format.setVersion(3, 3);
        format.setProfile(QSurfaceFormat::CoreProfile);
        context.setFormat(format);
        if (!context.create())
            return false;
        surface.setFormat(context.format());
        surface.create();
        return context.makeCurrent(&surface);
    }
};

ThemeColors currentTheme() { return Theme::readColors(Theme::defaultDirectory() + "/theme/colors.toml"); }

QJsonArray problemsJson(const QList<Problem> &problems) {
    QJsonArray array;
    for (const auto &problem : problems)
        array.append(QJsonObject{{"path", problem.path}, {"message", problem.message},
                                 {"severity", problem.error ? "error" : "warning"}});
    return array;
}

int list(const QStringList &arguments) {
    Command command("list", "List every preset: the built-in ones and your own.");
    command.json();
    command.process(arguments);
    const Library library;
    if (command.parser.isSet("json")) {
        QJsonArray array;
        for (const auto &preset : library.presets())
            array.append(QJsonObject{{"name", preset.name}, {"author", preset.author}, {"builtin", preset.builtin},
                                     {"shadowsBuiltin", preset.shadowsBuiltin}, {"path", preset.path},
                                     {"family", preset.family},
                                     {"features", QJsonArray::fromStringList(preset.features)}});
        // The user's lists, Favorites and Skipped first, as the window keeps
        // them in lists.json beside the presets folder. Only presets there
        // are, by the names the list above gives them: a list keeps the name
        // of one that is gone, for when it comes back.
        const Rotation rotation(library, QFileInfo(library.userDirectory()).dir().filePath("lists.json"));
        QJsonArray lists;
        for (const auto &list : rotation.lists()) {
            QJsonArray names;
            for (const auto &name : list.presets)
                if (const int index = library.indexOf(name); index >= 0)
                    names.append(library.presets()[index].name);
            lists.append(QJsonObject{{"name", list.name}, {"presets", names}});
        }
        print({{"presets", array}, {"lists", lists}, {"directory", library.userDirectory()}});
    } else {
        for (const auto &preset : library.presets())
            print(stdout, preset.builtin           ? preset.name
                          : preset.shadowsBuiltin ? preset.name + "  (your copy, hiding the built-in)"
                                                  : preset.name + "  (yours)");
    }
    return 0;
}

int show(const QStringList &arguments) {
    Command command("show", "Print a preset's JSON, to read or to start a new one from.");
    command.takes("preset", "A preset's name, or a file.");
    command.process(arguments);
    QString error;
    const QJsonObject preset = Library().find(command.argument(0), &error);
    if (preset.isEmpty())
        return fail(error);
    fputs(QJsonDocument(preset).toJson().constData(), stdout);
    return 0;
}

int check(const QStringList &arguments) {
    Command command("check", "Report every problem in one or more presets. Exits 1 when any has an error.");
    command.takes("presets", "Preset names or files.", "<preset>...", std::numeric_limits<int>::max());
    command.json();
    command.process(arguments);
    if (command.parser.positionalArguments().isEmpty())
        return fail("Give check a preset name or file.");
    const Library library;
    // With a graphics context the generated shaders are compiled too; without
    // one, the check still covers everything written in the preset.
    Headless gl;
    const bool haveGl = gl.create();
    if (!haveGl)
        fail("No OpenGL here, so the shaders are not checked, only what is written in the preset.");
    bool failed = false;
    QJsonArray results;
    for (const auto &argument : command.parser.positionalArguments()) {
        QString error;
        const QJsonObject json = library.find(argument, &error);
        QList<Problem> problems;
        if (json.isEmpty()) {
            problems.append(Problem{"", error, true});
        } else {
            const CompiledPreset compiled = presets::compile(json);
            problems = compiled.problems;
            if (compiled.ok() && haveGl) {
                Engine engine;
                QOpenGLFramebufferObject target(64, 64);
                engine.setPreset(compiled, 0);
                engine.render(AudioFrame(), 1.0 / 60, target.handle(), 64, 64);
                if (!engine.error().isEmpty())
                    problems.append(Problem{"", engine.error(), true});
            }
        }
        bool ok = true;
        for (const auto &problem : problems) {
            ok = ok && !problem.error;
            if (!command.parser.isSet("json"))
                print(problem.error ? stderr : stdout,
                      QString("%1: %2%3%4").arg(argument, problem.error ? "" : "warning: ",
                                                problem.path.isEmpty() ? "" : problem.path + ": ", problem.message));
        }
        failed = failed || !ok;
        results.append(QJsonObject{{"preset", argument}, {"ok", ok}, {"problems", problemsJson(problems)}});
        if (ok && !command.parser.isSet("json"))
            print(stdout, argument + ": ok");
    }
    if (command.parser.isSet("json"))
        print({{"ok", !failed}, {"presets", results}});
    return failed ? 1 : 0;
}

// A line of text as the engine wants it: white on nothing.
QImage titleImage(const QString &text) {
    QFont font = QGuiApplication::font();
    font.setPixelSize(120);
    font.setWeight(QFont::Bold);
    const QFontMetrics metrics(font);
    QImage image(metrics.horizontalAdvance(text) + 48, metrics.height() + 32, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setPen(Qt::white);
    painter.setFont(font);
    painter.drawText(image.rect(), Qt::AlignCenter, text);
    return image;
}

qint64 median(std::vector<qint64> values) {
    if (values.empty())
        return 0;
    std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
    return values[values.size() / 2];
}

// What render is to make, in numbers.
struct Shot {
    int width = 0, height = 0, fps = 0, sheet = 1;
    double seconds = 0, start = 0, blend = 0;
};

// Reads them from the options, and gives what is wrong with them, if
// anything: out of range, or not a number, is said rather than changed.
QString readShot(const QCommandLineParser &parser, Shot *shot) {
    // nan is false in every comparison, so it is no number either.
    const auto number = [&](const char *option, double low, double high, double *to) {
        bool isNumber = false;
        *to = parser.value(option).toDouble(&isNumber);
        return isNumber && *to >= low && *to <= high;
    };
    const auto count = [&](const char *option, int high, int *to) {
        *to = parser.value(option).toInt();
        return *to >= 1 && *to <= high;
    };
    static const QRegularExpression picture("^(\\d+)x(\\d+)$", QRegularExpression::CaseInsensitiveOption);
    const auto size = picture.match(parser.value("size"));
    shot->width = size.captured(1).toInt();
    shot->height = size.captured(2).toInt();
    if (std::min(shot->width, shot->height) < 16 || std::max(shot->width, shot->height) > 8192)
        return "--size wants WIDTHxHEIGHT, such as 1920x1080, each from 16 to 8192.";
    if (!number("seconds", 0, 3600, &shot->seconds) || shot->seconds == 0)
        return "--seconds wants a number over 0, up to 3600.";
    if (!count("fps", 480, &shot->fps))
        return "--fps wants a whole number from 1 to 480.";
    if (!count("sheet", 64, &shot->sheet))
        return "--sheet wants a count from 1 to 64.";
    if (!number("blend", 0, 3600, &shot->blend))
        return "--blend wants seconds, from 0 to 3600.";
    if (!number("start", 0, 3600, &shot->start) || shot->start >= shot->seconds)
        return "--start wants a time in seconds before --seconds is up.";
    return {};
}

int render(const QStringList &arguments) {
    Command command("render", "Render a preset to a PNG, or every frame to PNGs, without opening a window, "
                              "reacting to a built-in test loop or to an audio file.");
    command.takes("preset", "A preset's name, or a file.");
    command.parser.addOptions({
        {{"o", "output"}, "Where to write the PNG (default: <preset>.png).", "file"},
        {"size", "Picture size (default 1280x720).", "WxH", "1280x720"},
        {"seconds", "How long to run before the picture is taken (default 6).", "seconds", "6"},
        {"fps", "Frames per second to simulate (default 60).", "fps", "60"},
        {"audio", "Audio to react to: any file ffmpeg reads, or raw 48 kHz stereo .f32.", "file"},
        {"palette", "Use this palette instead of the preset's own.", "name"},
        {"sheet", "Tile this many evenly spaced frames into one picture.", "count", "1"},
        {"then", "Change to this preset halfway through, to see the two change over.", "preset"},
        {"blend", "How long that change takes, in seconds (default 4).", "seconds", "4"},
        {"transition", "The change's pattern: " + presets::transitionStyles().join(", ") + ".", "style", "mixed"},
        {"title", "Write this into the picture, as a new track's name is.", "text"},
        {"visitors", "Let the built-in visitors drop in, as they do in the window."},
        {"drift", "Let the colors drift, as they do in the window, but every few seconds."},
        {"frames", "Write every frame instead, as <dir>/00001.png and on, to make a video from.", "dir"},
        {"start", "With --frames, the first frame to write, in seconds (default 0), so the trails have built "
                  "up.", "seconds", "0"},
    });
    command.json();
    command.process(arguments);

    QString error;
    const Library library;
    const QJsonObject json = library.find(command.argument(0), &error);
    if (json.isEmpty())
        return fail(error);
    const CompiledPreset compiled = presets::compile(json);
    if (!compiled.ok())
        return fail(command.argument(0) + ": " + compiled.firstError());

    Shot shot;
    if (const QString wrong = readShot(command.parser, &shot); !wrong.isEmpty())
        return fail(wrong);
    const auto [width, height, fps, sheet, seconds, start, blend] = shot;
    const QString frames = command.parser.value("frames");
    if (!frames.isEmpty() && (sheet > 1 || command.parser.isSet("output")))
        return fail("--frames writes every frame, so it takes neither --sheet nor --output.");
    if (command.parser.isSet("start") && frames.isEmpty())
        return fail("--start is for --frames.");
    if (!frames.isEmpty() && !QDir().mkpath(frames))
        return fail("Could not make " + frames);
    QString palette = command.parser.value("palette");
    if (!palette.isEmpty() && !presets::paletteNames().contains(palette))
        return fail("Unknown palette '" + palette + "'. Use one of: " + presets::paletteNames().join(", "));

    CompiledPreset second;
    if (command.parser.isSet("then")) {
        const QJsonObject other = library.find(command.parser.value("then"), &error);
        if (other.isEmpty())
            return fail(error);
        second = presets::compile(other);
        if (!second.ok())
            return fail(command.parser.value("then") + ": " + second.firstError());
    }
    const int transition = int(presets::transitionStyles().indexOf(command.parser.value("transition")));
    if (transition < 0)
        return fail("--transition wants one of: " + presets::transitionStyles().join(", "));

    const int total = qMax(1, int(std::lround(seconds * fps)));
    std::vector<float> samples;
    const bool fromFile = command.parser.isSet("audio");
    // The frames' sound, which can run half a frame past --seconds.
    if (fromFile && !decodeAudio(command.parser.value("audio"), qint64(total) * 48000 / fps, &samples, &error))
        return fail(error);
    // What is written begins here; the change and the title fall in it.
    const int first = qMin(total - 1, int(std::lround(start * fps)));
    const int written = total - first;
    // A sheet takes a frame for each of its pictures, and is at most 16384
    // across and down, which a picture viewer still opens.
    if (sheet > total)
        return fail(QString("--sheet %1 takes %1 frames, and there are %2: ask for more --seconds or --fps.")
                        .arg(sheet)
                        .arg(total));
    const int sheetColumns = int(std::ceil(std::sqrt(double(sheet))));
    const int sheetRows = (sheet + sheetColumns - 1) / sheetColumns;
    if (sheet > 1 && (width * sheetColumns > 16384 || height * sheetRows > 16384))
        return fail(QString("A sheet of %1 at %2x%3 would be %4x%5, over 16384: ask for fewer pictures or a smaller --size.")
                        .arg(sheet)
                        .arg(width)
                        .arg(height)
                        .arg(width * sheetColumns)
                        .arg(height * sheetRows));

    Headless gl;
    if (!gl.create())
        return fail("Could not create an OpenGL context to render with.");
    QImage result;
    // With a sheet, the average over its pictures; the gaps between them
    // would count as dark.
    Exposure exposure;
    // What a frame costs: the time to draw it, and its vertices, the
    // measure of how much is drawn (each frame's count is known once the
    // next one starts). The first frame builds the shaders, so it is left
    // out, and the time is the middle one, which a stall elsewhere on the
    // machine doesn't move.
    std::vector<qint64> times;
    qint64 vertices = 0;
    {
        Engine engine;
        engine.setTheme(currentTheme());
        engine.setPaletteOverride(palette);
        engine.setPreset(compiled, 0);
        engine.setTransitionStyle(transition);
        if (command.parser.isSet("visitors")) {
            QList<CompiledPreset> pool;
            for (const QJsonObject &visitor : Library::visitors())
                pool.append(presets::compile(visitor));
            // Often enough to turn up in a short render.
            engine.setVisitors(pool, 8);
        }
        QOpenGLFramebufferObject target(width, height);
        Analyzer analyzer;
        double nextDrift = 4 + QRandomGenerator::global()->bounded(3.0);
        // Each frame's share of the sound starts where its time falls, so
        // rates that don't divide 48 kHz (144, 165 fps) don't drift.
        const qint64 rate = analyzer.sampleRate();
        std::vector<float> chunk(size_t(rate / fps + 1) * 2);
        const int columns = sheetColumns, rows = sheetRows;
        if (sheet > 1) {
            result = QImage(width * columns, height * rows, QImage::Format_RGB32);
            result.fill(Qt::black);
        }
        int taken = 0;
        QElapsedTimer clock;
        for (int frame = 0; frame < total; ++frame) {
            const qint64 position = qint64(frame) * rate / fps;
            const int perFrame = int(qint64(frame + 1) * rate / fps - position);
            if (fromFile) {
                // Past the end of the file there is silence.
                for (size_t i = 0; i < size_t(perFrame) * 2; ++i) {
                    const size_t at = size_t(position) * 2 + i;
                    chunk[i] = at < samples.size() ? samples[at] : 0.f;
                }
            } else {
                synthesize(chunk.data(), perFrame, position, int(rate));
            }
            analyzer.push(chunk.data(), perFrame);
            if (frame == first + written / 2 && command.parser.isSet("then"))
                engine.setPreset(second, blend);
            if (frame == first + written / 3 && command.parser.isSet("title"))
                engine.showText(titleImage(command.parser.value("title")));
            if (command.parser.isSet("drift") && double(frame) / fps >= nextDrift) {
                nextDrift += 4 + QRandomGenerator::global()->bounded(3.0);
                palette = presets::driftPalette(palette);
                engine.setPaletteOverride(palette);
            }
            engine.setProgress(double(frame) / total);
            const AudioFrame &heard = analyzer.analyze(1.0 / fps);
            // Timed to the end of the drawing, so the graphics card's share
            // counts, and the vertices are those of the frame just drawn.
            clock.start();
            engine.render(heard, 1.0 / fps, target.handle(), width, height);
            QOpenGLContext::currentContext()->functions()->glFinish();
            if (frame > 0) {
                times.push_back(clock.nsecsElapsed());
                vertices += engine.vertexCount();
            }
            if (!engine.error().isEmpty())
                return fail(command.argument(0) + ": " + engine.error());
            if (!frames.isEmpty() && frame >= first) {
                const QString path = QDir(frames).filePath(QString("%1.png").arg(frame - first + 1, 5, 10, QChar('0')));
                // Light compression: these are for ffmpeg, and the heavy kind takes longer than the drawing.
                if (!target.toImage().convertToFormat(QImage::Format_RGB32).save(path, "PNG", 80))
                    return fail("Could not write " + path);
            }
            // Sheet frames are spread over the run and end on the last one.
            if (sheet > 1 && frame + 1 == (qint64(taken + 1) * total) / sheet) {
                const QImage tile = target.toImage();
                QPainter painter(&result);
                painter.drawImage((taken % columns) * width, (taken / columns) * height, tile);
                const Exposure seen = measureExposure(tile);
                exposure.clipped += seen.clipped / sheet;
                exposure.mean += seen.mean / sheet;
                ++taken;
            }
        }
        if (sheet == 1) {
            result = target.toImage().convertToFormat(QImage::Format_RGB32);
            exposure = measureExposure(result);
        }
    }

    if (!frames.isEmpty()) {
        if (command.parser.isSet("json"))
            print({{"frames", QFileInfo(frames).absoluteFilePath()}, {"count", written}, {"fps", fps},
                   {"width", width}, {"height", height}, {"preset", compiled.name},
                   {"problems", problemsJson(compiled.problems)}});
        else
            print(stdout, QString("Wrote %1 frames to %2").arg(written).arg(frames));
        return 0;
    }

    QString output = command.parser.value("output");
    if (output.isEmpty())
        output = Library::slug(compiled.name) + ".png";
    if (!result.save(output))
        return fail("Could not write " + output);
    if (command.parser.isSet("json"))
        print({{"output", QFileInfo(output).absoluteFilePath()}, {"width", result.width()},
               {"height", result.height()}, {"preset", compiled.name},
               {"clipped", std::round(exposure.clipped * 1000) / 1000},
               {"mean", std::round(exposure.mean * 1000) / 1000},
               {"ms", std::round(double(median(times)) / 1e4) / 100},
               {"vertices", times.empty() ? 0 : vertices / qint64(times.size())},
               {"problems", problemsJson(compiled.problems)}});
    else
        print(stdout, "Wrote " + output);
    return 0;
}

int create(const QStringList &arguments) {
    Command command("new", "Start a preset of your own, blank or copied from another, and print its file.");
    command.takes("name", "What to call it.");
    command.parser.addOption({"from", "Copy this preset instead of starting blank.", "preset"});
    command.json();
    command.process(arguments);
    const QString name = command.argument(0).trimmed();
    if (name.isEmpty())
        return fail("Give the new preset a name.");
    Library library;
    if (library.indexOf(name) >= 0)
        return fail("There is already a preset called '" + name + "'.");
    QString error;
    QJsonObject preset = presets::blank(name);
    if (command.parser.isSet("from")) {
        preset = library.find(command.parser.value("from"), &error);
        if (preset.isEmpty())
            return fail(error);
        preset["name"] = name;
        preset.remove("author");
    }
    const QString path = library.save(preset, &error);
    if (path.isEmpty())
        return fail(error);
    if (command.parser.isSet("json"))
        print({{"name", name}, {"path", path}});
    else
        print(stdout, path);
    return 0;
}

const QString tooOld = "The running Trance is older than this command; restart it.";

// The words that steer a running Trance, and what each sends it. Adding
// one here is all it takes, but for its line in cliSummary(), which a test
// holds to this list.
struct Steering {
    const char *word;
    const char *request; // the word the window takes; see remote.h
    const char *about;
    const char *argument = nullptr, *argumentAbout = nullptr, *missing = nullptr;
};
const char *const toKey = "Tell a running Trance to do this. Bind it to a key.";
const Steering steerings[] = {
    {"next", "Next", toKey},
    {"previous", "Previous", toKey},
    {"random", "Random", toKey},
    {"preset", "Select", "Switch a running Trance to the named preset.", "name", "The preset to show.",
     "Give preset a name; trance list shows them."},
    {"lock", "ToggleLock", toKey},
    {"current", "Current",
     "Print the name of the preset a running Trance shows. With --json, an object of preset (that name), source "
     "(what it listens to, as trance sources lists it) and locked (whether the preset is held)."},
    {"mashup", "Mashup", toKey},
    {"source", "Source",
     "Have a running Trance listen to something else: an id from trance sources, or an application's name.",
     "source", "system, microphone, demo, app:Spotify, or just Spotify.",
     "Give source something to listen to; trance sources lists what there is."},
    {"quit", "Quit", "Close a running Trance, unless it has unsaved changes."},
};

const Steering *steeringFor(const QString &word) {
    for (const Steering &steering : steerings)
        if (word == QLatin1String(steering.word))
            return &steering;
    return nullptr;
}

// What the window answered a steering word, as the command's exit and output.
int readReply(const QString &word, bool json, const QString &reply, const QString &argument) {
    if (reply == "unsaved")
        return fail("Trance has unsaved changes to the preset it shows; save or discard them in the window first.");
    // A window from before this command, which answers a word it doesn't
    // know "unknown", or "no" before 0.4.3 (Quit never answers "no").
    if (reply == "unknown" || ((word == "quit" || json) && reply == "no"))
        return fail(tooOld);
    if (json) {
        const QJsonObject state = QJsonDocument::fromJson(reply.mid(3).toUtf8()).object();
        if (!reply.startsWith("ok ") || state.isEmpty())
            return fail("The running Trance answered something this command can't read: " + reply);
        print(state);
        return 0;
    }
    const bool done = reply == "ok" || reply.startsWith("ok ");
    if (word == "preset" && reply == "broken")
        return fail("'" + argument + "' couldn't be shown: the window says why.");
    if (word == "preset" && !done)
        return fail("No preset called '" + argument + "'.");
    if (word == "mashup" && !done)
        return fail("No mash-up came together this time; try again.");
    if (word == "current")
        print(stdout, reply.mid(3));
    return 0;
}

// Sends one call to the running Trance.
int steer(const QStringList &arguments) {
    const QString word = arguments.value(1);
    const Steering &steering = *steeringFor(word);
    Command command(word, steering.about);
    if (steering.argument)
        command.takes(steering.argument, steering.argumentAbout);
    if (word == "current")
        command.json();
    command.process(arguments);
    const bool json = word == "current" && command.parser.isSet("json");
    if (steering.argument && command.argument(0).isEmpty())
        return fail(steering.missing);
    QString request = json ? QString("State") : QString(steering.request);
    if (steering.argument)
        request += ' ' + command.argument(0);
    QString reply;
    const remote::Sent sent = remote::send(request, &reply);
    // What quitting is for, nothing running, is already so.
    if (sent == remote::Sent::NoWindow && word == "quit") {
        print(stdout, "Trance isn't running.");
        return 0;
    }
    if (sent == remote::Sent::NoWindow)
        return fail("Trance isn't running.");
    if (sent == remote::Sent::NoAnswer)
        return fail("Trance didn't answer in time; it may still do it.");
    return readReply(word, json, reply, command.argument(0));
}

// This program's version and the running window's, which is older after an
// update until it is restarted.
// What this trance can do, for a script or the Omarchy plugin to check
// rather than read the help, whose words may change: wallpaper and
// screensaver where it was built with them, wallpaper-hide, the words on
// the wallpaper's input, and lists, the lists in `list --json`. Each word
// stays for as long as what it names.
QJsonArray capabilities() {
    QJsonArray can{"lists"};
#ifdef TRANCE_LAYER_SHELL
    for (const char *word : {"wallpaper", "wallpaper-hide", "screensaver"})
        can.append(word);
#endif
    return can;
}

int version(const QStringList &arguments) {
    Command command("version", "Print this trance's version and the running window's, which stays older after "
                               "an update until the window is restarted.");
    command.json();
    command.process(arguments);
    QString reply;
    // A window that doesn't answer is reported as not running, as before.
    const bool running = remote::send("Version", &reply) == remote::Sent::Answered;
    // Empty for a window older than 0.4.3, which has no Version to answer.
    const QString window = running && reply.startsWith("ok ") ? reply.mid(3) : QString();
    if (command.parser.isSet("json")) {
        print({{"version", QCoreApplication::applicationVersion()}, {"running", running}, {"window", window},
               {"capabilities", capabilities()}});
        return 0;
    }
    print(stdout, QString("trance %1, window %2")
                      .arg(QCoreApplication::applicationVersion(),
                           !running           ? QString("not running")
                           : window.isEmpty() ? QString("older than 0.4.3; restart it to update")
                                              : window));
    return 0;
}

// What there is to listen to, as the sound system reports it right now.
int sources(const QStringList &arguments) {
    Command command("sources", "List what Trance can listen to: everything, one application, or one device.");
    command.json();
    command.process(arguments);
    QList<AudioCapture::Node> nodes;
    QString error;
    if (!AudioCapture::listNodes(&nodes, &error))
        return fail(error);
    const QVariantList list = AudioCapture::describe(nodes, {});
    if (command.parser.isSet("json")) {
        print(QJsonObject{{"sources", QJsonArray::fromVariantList(list)}});
        return 0;
    }
    for (const auto &entry : list) {
        const QVariantMap source = entry.toMap();
        print(stdout, QString("%1  %2").arg(source.value("id").toString(), -34).arg(source.value("label").toString()));
    }
    return 0;
}

} // namespace

std::optional<int> handOver(const QStringList &arguments) {
    // A file that is there goes by where it is, as the window may have
    // been started in another folder; anything else by name.
    const QString wanted = arguments.value(0);
    const QFileInfo file(wanted);
    const bool isFile = !wanted.isEmpty() && file.isFile();
    const QString request = wanted.isEmpty() ? QString("Current")
                            : isFile         ? "Open " + file.absoluteFilePath()
                                             : "Select " + wanted;
    QString reply;
    const remote::Sent sent = remote::send(request, &reply);
    if (sent == remote::Sent::NoWindow)
        return std::nullopt;
    if (sent == remote::Sent::NoAnswer)
        return fail("Trance is already running, but didn't answer in time; it may still do it.");
    if (wanted.isEmpty()) {
        print(stdout, "Trance is already running.");
        return 0;
    }
    if (isFile && reply == "no")
        return fail(QString("Trance is already running, but couldn't open %1; trance check %1 says why.").arg(wanted));
    if (isFile && reply == "broken")
        return fail(QString("Trance is already running and opened %1 in its editor, but it has a mistake, so the "
                            "picture is as it was; trance check %1 lists what to fix.")
                        .arg(wanted));
    if (const int code = readReply("preset", false, reply, wanted))
        return code;
    print(stdout, QString("Trance is already running; it shows %1 now.").arg(wanted));
    return 0;
}

QJsonObject info() {
    // Each setting as the format has it, without the words the editor
    // shows for it, which can change without the format changing.
    const auto plain = [](const QVariantList &fields) {
        QJsonArray array;
        for (const QVariant &field : fields) {
            QVariantMap map = field.toMap();
            map.remove("label");
            map.remove("help");
            array.append(QJsonObject::fromVariantMap(map));
        }
        return array;
    };
    const QVariantMap schema = presets::schema();
    QJsonObject layers;
    const QVariantMap layerFields = schema.value("layers").toMap();
    for (auto it = layerFields.begin(); it != layerFields.end(); ++it)
        layers.insert(it.key(), plain(it.value().toList()));

    QJsonArray palettes;
    for (const QString &name : presets::paletteNames()) {
        const QStringList stops = presets::paletteStops(name);
        QJsonObject palette{{"name", name}, {"stops", QJsonArray::fromStringList(stops)},
                            {"family", presets::colorFamily(stops)}};
        // Made of the desktop theme's colors, by name, rather than of its own.
        if (!stops.isEmpty() && !stops.first().startsWith('#'))
            palette.insert("theme", true);
        palettes.append(palette);
    }

    // The preset list's filters, and what each built-in is sorted under.
    // Read from the app itself, so the user's own presets never count.
    QJsonArray features;
    for (const QString &name : presets::featureNames()) {
        const FeatureDoc doc = presets::featureDoc(name);
        features.append(QJsonObject{{"name", name}, {"label", doc.label}, {"icon", doc.icon}});
    }
    QJsonArray builtins;
    const QDir folder(":/presets");
    for (const QString &file : folder.entryList({"*.json"}, QDir::Files, QDir::Name)) {
        const QJsonObject preset = Library::readFile(folder.filePath(file), nullptr);
        builtins.append(QJsonObject{{"name", preset.value("name")},
                                    {"family", presets::colorFamily(presets::presetPalette(preset))},
                                    {"features", QJsonArray::fromStringList(presets::features(preset))}});
    }
    return {{"requirements", QJsonObject{{"qt", requirements::qt}, {"opengl", requirements::opengl},
                                         {"windows", requirements::windows}}},
            {"palettes", palettes},
            {"layerTypes", QJsonArray::fromStringList(presets::layerTypes())},
            {"transitions", QJsonArray::fromStringList(presets::transitionStyles())},
            {"colorFamilies", QJsonArray::fromStringList(presets::colorFamilies())},
            {"features", features},
            {"presets", builtins},
            {"schema", QJsonObject{{"feedback", plain(schema.value("feedback").toList())},
                                   {"post", plain(schema.value("post").toList())},
                                   {"background", plain(schema.value("background").toList())},
                                   {"layers", layers},
                                   {"themeColors", QJsonArray::fromStringList(presets::themeColorNames())},
                                   {"variables", QJsonArray::fromStringList(presets::variableNames())},
                                   {"functions", QJsonArray::fromStringList(expr::functionNames())}}}};
}

namespace {

// What this Trance supports, for scripts: the website reads it as
// docs/info.json rather than reading the source.
int infoCommand(const QStringList &arguments) {
    Command command("info", "Say what this Trance needs and supports: its requirements, palettes, layer types "
                            "and the preset format's settings.");
    command.json();
    command.process(arguments);
    const QJsonObject all = info();
    if (command.parser.isSet("json")) {
        print(all);
        return 0;
    }
    print(stdout, QString("Trance %1, for Qt %2 or newer, OpenGL %3, and Windows %4 or later")
                      .arg(QCoreApplication::applicationVersion(), requirements::qt, requirements::opengl,
                           requirements::windows));
    const QJsonArray palettes = all.value("palettes").toArray();
    const auto theme = std::count_if(palettes.begin(), palettes.end(),
                                     [](const QJsonValue &palette) { return palette["theme"].toBool(); });
    print(stdout, QString("%1 palettes, %2 of them the desktop theme's").arg(palettes.size()).arg(theme));
    print(stdout, "Layers: " + presets::layerTypes().join(", "));
    print(stdout, "Transitions: " + presets::transitionStyles().join(", "));
    print(stdout, "trance info --json for all of it, the format's settings included");
    return 0;
}

// As the hey and basecamp tools do: one shared copy, linked into Claude Code, found directly by Codex.
int skill(const QStringList &arguments) {
    Command command("skill", "Print the agent skill, or install it for your coding agents with: skill install.");
    command.takes("install", "Copy to ~/.agents/skills/trance and link into ~/.claude/skills",
                                         "[install]");
    command.process(arguments);
    QFile bundled(":/skill.md");
    if (!bundled.open(QIODevice::ReadOnly))
        return 1;
    const QByteArray text = bundled.readAll();
    if (command.argument(0).isEmpty()) {
        fputs(text.constData(), stdout);
        return 0;
    }
    if (command.argument(0) != "install")
        return fail("Use trance skill to print the skill, or trance skill install.");
    const QDir home = QDir::home();
    const QString directory = home.filePath(".agents/skills/trance");
    // Writes the skill there. One that differs, edited by hand or an older
    // Trance's, is kept beside it as SKILL.md.bak first, so nothing typed
    // into it is lost.
    const auto install = [&text](const QString &folder) {
        const QString path = folder + "/SKILL.md";
        QFile before(path);
        if (before.open(QIODevice::ReadOnly) && before.readAll() != text) {
            before.close();
            QFile::remove(path + ".bak");
            if (!QFile::copy(path, path + ".bak"))
                return fail("Could not keep " + path + " as " + path + ".bak; leaving it alone.");
            print(stdout, "Kept the one that was there as " + path + ".bak");
        }
        QSaveFile file(path);
        if (!QDir().mkpath(folder) || !file.open(QIODevice::WriteOnly) || file.write(text) < 0 || !file.commit())
            return fail("Could not write " + path);
        print(stdout, "Installed " + path);
        return 0;
    };
    if (const int failed = install(directory))
        return failed;
    if (!home.exists(".claude"))
        return 0;
    const QString link = home.filePath(".claude/skills/trance");
#ifdef Q_OS_WIN
    // A link is not to be had for the asking on Windows, so Claude Code
    // gets a copy of its own.
    return install(link);
#else
    // A link of Trance's own is made again; anything else there, a folder
    // or a link to somewhere else, is the user's and left alone. The link
    // names the folder in full, so it holds wherever ~/.claude really is.
    const QFileInfo existing(link);
    if (existing.isSymLink() && QFileInfo(existing.symLinkTarget()).canonicalFilePath() != QFileInfo(directory).canonicalFilePath())
        return fail(link + " links to " + existing.symLinkTarget() + "; leaving it alone.");
    if (existing.isSymLink())
        QFile::remove(link);
    else if (existing.exists())
        return fail(link + " exists and is not a link; leaving it alone.");
    if (!home.mkpath(".claude/skills") || !QFile::link(QFileInfo(directory).absoluteFilePath(), link))
        return fail("Could not link " + link);
    print(stdout, "Linked " + link);
    return 0;
#endif
}

int help(const QStringList &arguments) {
    const QString topic = arguments.value(2);
    if (topic == "manual") {
        QFile guide(":/manual.md");
        if (!guide.open(QIODevice::ReadOnly))
            return 1;
        fputs(guide.readAll().constData(), stdout);
        return 0;
    }
    // Not help itself, nor --help or -h, which would come straight back here.
    if (isCliCommand(topic) && topic != "help" && !topic.startsWith('-'))
        return runCli({arguments[0], topic, "--help"});
    print(stdout, "Usage: trance <command> [options]\n\n" + cliSummary());
    return 0;
}

} // namespace

Exposure measureExposure(const QImage &image) {
    const QImage pixels = image.convertToFormat(QImage::Format_RGB32);
    Exposure result;
    if (pixels.isNull())
        return result;
    qint64 clipped = 0;
    double light = 0;
    for (int y = 0; y < pixels.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(pixels.constScanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            const int r = qRed(line[x]), g = qGreen(line[x]), b = qBlue(line[x]);
            clipped += std::max({r, g, b}) >= 250;
            light += 0.299 * r + 0.587 * g + 0.114 * b;
        }
    }
    const double count = double(pixels.width()) * pixels.height();
    result.clipped = double(clipped) / count;
    result.mean = light / 255.0 / count;
    return result;
}

QString cliSummary() {
    return "Visualizer:\n"
           "  open [preset]                 Open the window, on the last preset by default;\n"
           "                                with one open, show the preset there\n\n"
           "On the desktop (Linux, with a layer shell such as Hyprland's):\n"
           "  wallpaper [--glass]           Draw behind the windows; --glass over the desktop's own wallpaper\n"
           "                                Reads hide and show, a line each, on its standard input\n"
           "  screensaver                   Cover every screen until a key, a click or the mouse\n\n"
           "Steering a running Trance (bind these to keys):\n"
           "  next | previous | random      Change preset\n"
           "  preset <name>                 Show the named preset\n"
           "  mashup                        Put a new preset together from parts of others\n"
           "  lock                          Hold the current preset, or let go of it\n"
           "  current [--json]              Print the current preset's name; --json adds source and lock\n"
           "  source <what>                 Listen to system, microphone, demo, or one app (source Spotify)\n"
           "  quit                          Close it, unless it has unsaved changes\n"
           "  version                       Print this trance's version and the running window's\n\n"
           "Commands that need no window (trance help <command> for options):\n"
           "  list                          List presets\n"
           "  sources                       List what there is to listen to\n"
           "  show <preset>                 Print a preset's JSON\n"
           "  new <name> [--from preset]    Start a preset of your own\n"
           "  check <preset>...             Report every problem in a preset\n"
           "  render <preset>               Render a preset to a PNG, or every frame of it\n"
           "  info                          What this Trance needs and supports, for scripts\n"
           "  help manual                   How to make an effect: every setting and why\n"
           "  skill [install]               Print the skill for coding agents, or install it";
}

bool isCliCommand(const QString &word) {
    return steeringFor(word) || QStringList{"list", "show", "new", "check", "render", "version", "sources", "info",
                                            "skill", "help", "--help", "-h", "--version"}
                                    .contains(word);
}

QStringList steeringWords() {
    QStringList words;
    for (const Steering &steering : steerings)
        words << steering.word;
    return words;
}

int runCli(const QStringList &arguments) {
    const QString command = arguments.value(1);
    return command == "list"     ? list(arguments)
           : command == "show"   ? show(arguments)
           : command == "new"    ? create(arguments)
           : command == "check"  ? check(arguments)
           : command == "render" ? render(arguments)
           : command == "skill"  ? skill(arguments)
           : command == "sources" ? sources(arguments)
           : command == "info"   ? infoCommand(arguments)
           : command == "version" || command == "--version" ? version(arguments)
           : steeringFor(command) ? steer(arguments)
                                  : help(arguments);
}

// Decodes the first `frames` stereo frames of any audio ffmpeg can read to
// the 48 kHz float stereo the analyzer takes; a shorter file gives fewer.
bool decodeAudio(const QString &path, qint64 frames, std::vector<float> *samples, QString *error) {
    const qint64 bytes = frames * 2 * qint64(sizeof(float));
    QByteArray raw;
    if (path.endsWith(".f32") || path.endsWith(".raw")) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            *error = "Could not read " + path;
            return false;
        }
        raw = file.read(bytes);
    } else {
        const QString ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) {
            *error = "ffmpeg is needed to read audio files; install it or pass raw .f32";
            return false;
        }
        // Only what is played is decoded, with a little over so that the
        // cut below falls on samples, not on ffmpeg's rounding.
        const QString duration = QString::number(double(frames) / 48000 + 0.1, 'f', 3);
        QProcess process;
        process.start(ffmpeg, {"-v", "error", "-i", path, "-t", duration, "-f", "f32le", "-ac", "2", "-ar", "48000", "-"});
        if (!process.waitForFinished(120000)) {
            *error = process.error() == QProcess::Timedout ? "ffmpeg timed out after 120 s reading " + path
                                                           : "Could not run ffmpeg for " + path;
            return false;
        }
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
            *error = "ffmpeg could not read " + path + ": " + QString::fromUtf8(process.readAllStandardError()).trimmed();
            return false;
        }
        raw = process.read(bytes);
    }
    samples->resize(size_t(raw.size()) / sizeof(float));
    if (!samples->empty())
        memcpy(samples->data(), raw.constData(), samples->size() * sizeof(float));
    return true;
}
