// The tests, one class for all of them so that a test runs by name
// (trance_tests <name>) and in the order declared here. Each file of
// tests/ holds the bodies for one subject, so a change to one compiles
// only that file.
#pragma once

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QMetaProperty>
#include <QLocalSocket>
#include <QLockFile>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QQmlApplicationEngine>
#include <QQmlEngineExtensionPlugin>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QPointer>
#include <QSignalSpy>
#include <QThread>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>
#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <mutex>
#include <numeric>
#include <set>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>
#ifdef Q_OS_WIN
#include <io.h>
#else
#include <unistd.h>
#endif

#include "audio.h"
#include "audiocapture.h"
#include "app.h"
#include "awake.h"
#include "cli.h"
#include "desktop.h"
#include "editor.h"
#include "engine.h"
#include "expr.h"
#include "library.h"
#include "mesh.h"
#include "preset.h"
#include "remote.h"
#include "requirements.h"
#include "shaderworker.h"
#include "visualizeritem.h"
#include "nowplaying.h"
#include "settings.h"
#include "theme.h"

class TranceTests : public QObject {
    Q_OBJECT

private slots:
    // window.cpp
    void initTestCase();

    // presets.cpp
    void formulasFollowTheUsualRules();
    void formulasNeverProduceInfinity();
    void chooseTakesTheNumbered();
    void statementsAssignAndCarryOver();
    void formulaMistakesAreExplained();
    void manyPointsComeOutAsOneByOne();
    void formulasBecomeShaderCode();

    // music.cpp
    void analyzerHearsTheBeat();
    void analyzerLevelsQuietAndLoudAlike();
    void analyzerPlacesATone();
    void spectrumRisesAtAnyRate();
    void analyzerTellsTheBandsApart();
    void binsReadTheSpectrumTheirOwnWay();
    void analyzerKnowsSilence();
    void analyzerOutlivesABrokenSample();
    void beatsAreFoundAtAnyFrameRate();
    void analyzerSettlesAfterSilence();
    void analyzerDropsAStoppedListening();
    void analyzerFallsSilentWhenNothingArrives();
    void analyzerTakesSoundFromAnotherThread();
    void windowsShareTheAnalysis();

    // presets.cpp
    void everyBuiltinPresetIsClean();
    void everyPresetFileIsBuiltIn();
    void readmeIsCurrent();
    void infoFileIsCurrent();
    void packageVersionIsCurrent();
    void everySettingIsExplained();
    void sectionsRunInOrder();
    void manualListsSettingsInTheEditorsOrder();
    void presetProblemsPointAtTheField();
    void pointNamesInLayerSettingsAreWarned();
    void pointNamesOutsideLayersAreWarned();
    void namesSetInVainAreWarned();
    void oneMistakeIsSaidOnce();
    void namesTheEngineSetsAgainAreWarned();
    void pointCodeNamesStayWithThePoint();
    void boxesSetNothing();
    void variablesNothingReadsAreWarned();
    void frameThrowingABoxAwayIsSaidOnItsRow();
    void engineNamesAreDeliberate();
    void mashupsTakeEveryPart();
    void engineReadsOnlySettingsThatExist();
    void presetCodeReachesTheShaders();
    void paletteTakesNamesListsAndThemeColors();
    void librarySavesBesideTheBuiltins();
    void librarySavesLookalikeNamesApart();
    void aMendedFileKeepsItsPlace();
    void palettesAreReadOneWay();
    void libraryExplainsABrokenFile();
    void rotationStepsPastABrokenFile();
    void rotationStepsPastAFileThatChangedWhileRunning();
    void timedChangeNeverSpinsOnAFailingFile();
    void presetThatDoesNotCompileIsToldAndLeftOut();
    void onlyALibraryPresetIsYours();
    void discardedNewPresetGoesBack();
    void saveIsNotAnotherPreset();
    void presetAddedWhileRunningIsFoundByName();
    void duplicateNamesKeepTheirOwnFiles();

    // filters.cpp
    void colorFamiliesComeFromTheColors();
    void featuresAreReadFromThePreset();
    void listsGatherPresetsByName();
    void listsThatCantBeWrittenStayAsTheyWere();
    void customFilterGathersTheUsersPresets();
    void secretPresetStaysSecret();
    void skippedPresetsNeverComeByThemselves();
    void changesKeepToTheFilter();
    void editorShowsThePresetsOwnPalette();
    void editorEditsUndoesAndSaves();
    void editorKnowsWhatWasEdited();
    void textThatDoesNotParseIsKept();
    void editorManagesLayersAndText();
    void editorFollowsEachLayer();
    void editorRenamesAndNeverWritesOverAnother();
    void presetPastedOverYoursLeavesItThere();
    void saveMindsAFileChangedOnDisk();
    void ownPresetOpenedByItsPathIsYours();
    void failedSaveAsChangesNothing();
    void undoStaysWithTheCopy();
    void showMovesThroughPresets();
    void previousGoesBackToWhatWasShowing();

    // drawing.cpp
    void engineDrawsEveryPreset_data();
    void engineDrawsEveryPreset();
    void ownVariablesKeepTheirRoom();
    void heldSettingsDrawAtTheirEnd();
    void texturedShapesShowThePictureAtAnyZoom();
    void maxBlendNeverGrowsPastTheLayer();
    void engineHoldsLineWidths();
    void sparksTakeTheColorWhereTheyAreBorn();
    void sparksAreBornAtAShapesCorners();
    void onlyAWaveShedsSparksUnseen();
    void coverHasNoHoles();
    void coverOutlivesHugeNumbers();
    void sparksFlyStraightIntoTheNextRoom();
    void sparksKeepToTheirRoom();
    void solidLayersHideDeepSparksBehindThem();
    void sparksWithDepthTurnWithTheirRoom();
    void solidWireframeHidesWhatIsBehindIt();
    void meshShapesAreClosed();
    void solidMeshHidesWhatIsBehindIt();
    void filledFacesAreLitFromWhereTheLightIs();
    void thicknessZeroDrawsNoLines();
    void meshFollowsItsPitch();
    void meshCopiesDrawAsLayers();
    void chooseIsTheSameInAShader();
    void clocksStartWithThePreset();
    void twoWindowsDrawOnePresetApart();
    void solidNeedsBlendOver();
    void checkWarnsOfCodeThatDoesNothing();
    void checkWarnsWhereTheEngineHoldsAValue();
    void engineReportsTheSettingsInEffect();
    void motionBoxesReadTheLastFrame();
    void codeReadsThePalette();
    void whatShowsNothingIsNotDrawn();
    void countsFarPastTheTopDrawTheMost();
    void layersLayDownTheSameLightAtAnyFrameRate_data();
    void layersLayDownTheSameLightAtAnyFrameRate();
    void leavingSparksKeepTheirFlow();
    void vectorsFollowThePicturesFlow();
    void shapesOpacityReadsItsColor();
    void layerLimitsAreToldAndHeld();
    void lightThatPilesUpKeepsItsHue();
    void barsKeepTheirOwnValues();
    void additiveBecomesBlend();
    void engineRunsThePresetsOwnCode();

    // rates.cpp
    void wireframeRowsKeepTheirTravel();
    void wireframeGroundKeepsItsPaceAcrossRows();
    void noiseIsTheSameOnTheCpuAndTheGpu();
    void vectorsAreTheSameLengthAtAnyRate();
    void frameCodeKeepsTimeInBuiltins();
    void powerOfZeroIsTheSameOnTheCpuAndTheGpu();
    void hugeNumbersNeverSpoilThePicture();
    void glassKeepsTheDesktopThroughAChange();
    void darkGradientsShowNoSteps();
    void aPaletteFadesOnWhileASliderIsDragged();
    void aWindowWiderThanTheCardStillHasAPicture();
    void blurSpreadsTheSameAtAnyRateAndSize();
    void stretchedSquareSitsOnTheScreensEdge();
    void sharpenIsTheSameAtAnyRate();
    void lightFlowRunsAlongTheLight();
    void postLooksStayOutOfTheTrail();
    void reliefKeepsTheHue();
    void fadeIsTheSameAtAnyRate();
    void colorFadeTakesOnlyTheColor();
    void bloomReachesTheSameShareOfTheScreenAtAnySize();
    void bloomTakesInEverySparkOfALargePicture();
    void pictureKeepsToTheLineLimit();

    // mashups.cpp
    void engineChangesPresetsWithoutACut();
    void engineDrawsWireframes();
    void changesLeaveUnseenWavesAlone();
    void changesThatRememberKeepTheirPlace();
    void texturedShapesStaySolidDuringInk();
    void transitionsDrawTheirOwnPatterns();
    void ripplesComeAndGoWithAChange();
    void ripplesAreTheSameAtAnyRate();
    void drawingLeavesTheSameWakeAtAnyRate();
    void wakeSettingsDrawOnlyWhenUsed();
    void onlyDrawingMovesTheWater();
    void presetsTakeBackgroundsAndInteractingLayers();
    void mashupsHoldTogether();
    void mashupsBorrowMotionOnlyFromPresetsThatMove();
    void mashupsTakeTheLightWithTheLayers();
    void mashupsKeepAShadeWithItsLayers();
    void mashupsThrowBackTrailsThatGatherLight();
    void overlayNamesTheMashupsPartsAndBlends();
    void mashupsBorrowLayersOnlyFromPresetsThatDraw();
    void mashupsBorrowNoMotionThatSetsItsOwnDecay();
    void exposureIsMeasured();
    void mashupExposureAudit();
    void engineWaitsForShadersBuiltElsewhere();
    void workerBuildsShadersOnItsOwnThread();

    // morph.cpp
    void linesSetOffAndArriveAsTheyAre();
    void dottedLinesKeepTheirDots();
    void linesKeepTheirPartners();
    void likeLayersPairUpFirst();
    void layersTurnIntoOneAnother();
    void changesStartAsThePresetWas_data();
    void changesStartAsThePresetWas();
    void changesOutshineNeitherPreset();
    void lateFramesDoNotFlash();
    void hiddenLinesDoNotJumpInFront();
    void sparksFlyOnInTheNextPreset();
    void sparksKeepTheirLooks();
    void sparksLastThroughAChange();
    void changesInARowKeepTheirSparksInBounds();
    void sparksThrownTooFarAreGone();
    void changesAreAsBrightAtAnyFrameRate();
    void gatherBreaksUpAndSettles();
    void changesCutShortLeaveNothingBehind();

    // music.cpp
    void tempoIsWithinABeat();
    void captureListsWhatThereIsToHear();
    void captureLeavesOutWhatIsNotPluggedIn();
    void captureStartsAndStops();
    void captureHearsWhatPlays();
    void demoTrackIsHeard();
    void aPlayerThatQuitsIsHeardToStop_data();
    void aPlayerThatQuitsIsHeardToStop();
    void aRefusalIsSaid();
    void titlesFollowWhatWindowsSaysIsPlaying();

    // show.cpp
    void shuffleShowsEveryPresetOnceARound();
    void shuffleRoundsLeaveMashupsOut();
    void shuffleRoundOutlastsAFilter();
    void overlayTellsWhatTheShuffleBrings();
    void showKeepsThePictureClearUnlessAsked();
    void eachSettingSaysOnlyItsOwnChange();
    void settingsReadAsBefore();
    void settingsReachWhatTheyDrive();
    void accentMeansOnChosenOrChanged();
    void everyFilterHasAnIcon();
    void catalogChangesOneRow();
    void eachCatalogChangeSaysOnlyItsOwn();
    void showAndAppShowQmlOnlyTheirOwn();
    void partsUseEachOtherOneWay();
    void engineKnowsNothingOfTheWindow();
    void deletedCopyMakesWayForAnotherDocument();
    void eachShowChangeSaysOnlyItsOwn();
    void eachDocumentChangeSaysOnlyItsOwn();
    void fieldsSayOnlyWhatChanged();
    void fieldsOutliveGarbageCollection();
    void editsKeepTheirDocument();
    void brokenFileOpensAsText();
    void renamedIsWhatOpensNextTime();
    void pickedPaletteShowsWhileDrifting();

    // commands.cpp
    void desktopRunsOnACopy();
    void hiddenWallpaperHoldsItsPreset();
    void screensaverSeesSomebodyComeBack();
    void desktopCommandsSayWhyTheyCant();
    void wallpaperHearsHideAndShow();
    void remoteSteersTheWindow();
    void cliTalksToTheWindow();
    void closingWindowIsNoWindow();
    void secondStartHandsOver();
    void renderWritesFrames();
    void renderJsonKeepsItsFields();
    void renderDecodesOnlyWhatItPlays();
    void smallThingsHoldUp();
    void commandsDoWhatTheySay();

    // window.cpp
    void colorsDriftSomewhereElse();
    void themeFallsBack();
    void themeReadsEveryColor();
    void themeFollowsHyprlandRounding();
    void pictureNeverStopsAsking_data();
    void pictureNeverStopsAsking();
    void windowLoadsEveryPanel();
    void listMenuKeepsThePreset();
    void savingLeavesTheListInPlace();
    void keysAnswerListsAndQuestions();
    void arrowsGoOnFromThePreset();
    void longMenuFitsTheWindow();
    void typedTextIsKept_data();
    void typedTextIsKept();
    void overlayKeepsItsSize();
    void screenStaysOnWhileThereIsSomethingToWatch();
    void askingToStayOnIsTakenBack();
    void problemsSayWhereTheyAre();
    void browserStarCost();
    void editorTickCost();
    void waitingForMusicIsSaidOnce();
    void newPresetTakesAPaste();

private:
    // Test presets are written with single quotes, to stay readable in C++.
    static QJsonObject fixture(const char *text)
    {
        return QJsonDocument::fromJson(QByteArray(text).replace('\'', '"')).object();
    }

    static double evaluate(const QString &source)
    {
        expr::Vars vars;
        vars.declare("pi", M_PI);
        expr::Program program;
        QString error;
        if (!program.parse(source, vars, &error))
            qFatal("%s: %s", qPrintable(source), qPrintable(error));
        return program.run(vars.values);
    }

    static QString parseError(const QString &source)
    {
        expr::Vars vars;
        expr::Program program;
        QString error;
        return program.parse(source, vars, &error) ? QString() : error;
    }

    // Feeds the analyzer sixty frames a second and returns the last one.
    template <typename Source>
    static AudioFrame play(Analyzer &analyzer, double seconds, Source source)
    {
        std::vector<float> chunk(800 * 2);
        AudioFrame frame;
        for (int i = 0; i < int(seconds * 60); ++i) {
            source(chunk.data(), 800, qint64(i) * 800);
            analyzer.push(chunk.data(), 800);
            frame = analyzer.analyze(1.0 / 60);
        }
        return frame;
    }

    static void write(const QString &path, const QByteArray &contents)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(contents);
    }

    // A command's exit code, and what it printed, which goes to a file for
    // the call rather than into the tests' own output.
    static QByteArray printed(const QStringList &arguments, int *code)
    {
        return printedBy([&] { return runCli(arguments); }, code);
    }

    // The same for any call that prints and gives an exit code.
    static QByteArray printedBy(const std::function<int()> &run, int *code)
    {
#ifdef Q_OS_WIN
        // The same as tmpfile, by the name Microsoft's library doesn't warn of.
        FILE *file = nullptr;
        tmpfile_s(&file);
#else
        FILE *file = std::tmpfile();
#endif
        if (!file)
            qFatal("No temporary file to print into");
        fflush(stdout);
#ifdef Q_OS_WIN
        const int out = _dup(_fileno(stdout));
        _dup2(_fileno(file), _fileno(stdout));
#else
        const int out = dup(fileno(stdout));
        dup2(fileno(file), fileno(stdout));
#endif
        *code = run();
        fflush(stdout);
#ifdef Q_OS_WIN
        _dup2(out, _fileno(stdout));
        _close(out);
#else
        dup2(out, fileno(stdout));
        close(out);
#endif
        QByteArray text;
        rewind(file);
        char buffer[4096];
        while (const size_t read = fread(buffer, 1, sizeof buffer, file))
            text.append(buffer, qsizetype(read));
        fclose(file);
        return text;
    }
};
