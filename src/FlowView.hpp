#pragma once

#include "AngleStudy.hpp"
#include "Comparison.hpp"
#include "Flow.hpp"
#include "GridStudy.hpp"
#include "Scene.hpp"
#include "Slice.hpp"
#include "Validation.hpp"

#include <QEvent>
#include <QList>
#include <QQuickItem>
#include <QString>
#include <QThreadPool>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <QQuickVTKItem.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <stop_token>
#include <vector>

class FlowView : public QQuickVTKItem
{
    Q_OBJECT
    Q_PROPERTY(double airDensity READ airDensity CONSTANT)
    Q_PROPERTY(int tunnelLength READ tunnelLength CONSTANT)
    Q_PROPERTY(int tunnelWidth READ tunnelWidth CONSTANT)
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    Q_PROPERTY(int progress READ progress NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(bool stlResolutionWarning READ stlResolutionWarning NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap result READ result NOTIFY statusChanged)
    Q_PROPERTY(bool hasLines READ hasLines NOTIFY statusChanged)
    Q_PROPERTY(bool studying READ studying NOTIFY statusChanged)
    Q_PROPERTY(int studyResolution READ studyResolution NOTIFY statusChanged)
    Q_PROPERTY(int studyProgress READ studyProgress NOTIFY statusChanged)
    Q_PROPERTY(QString studyError READ studyError NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap gridStudy READ gridStudy NOTIFY statusChanged)
    Q_PROPERTY(bool sweeping READ sweeping NOTIFY statusChanged)
    Q_PROPERTY(int angleProgress READ angleProgress NOTIFY statusChanged)
    Q_PROPERTY(QString angleError READ angleError NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap angleStudy READ angleStudy NOTIFY angleStudyChanged)
    Q_PROPERTY(bool hasBaseline READ hasBaseline NOTIFY baselineChanged)
    Q_PROPERTY(bool validating READ validating NOTIFY statusChanged)
    Q_PROPERTY(int validationProgress READ validationProgress NOTIFY statusChanged)
    Q_PROPERTY(QString validationError READ validationError NOTIFY statusChanged)
    Q_PROPERTY(QVariantList validationRows READ validationRows NOTIFY validationRowsChanged)
    Q_PROPERTY(double validationTolerance READ validationTolerance CONSTANT)

    Q_PROPERTY(bool linesVisible MEMBER linesVisible_ NOTIFY displayChanged)
    Q_PROPERTY(LineColor lineColor MEMBER lineColor_ NOTIFY displayChanged)
    Q_PROPERTY(bool gridVisible MEMBER gridVisible_ NOTIFY displayChanged)
    Q_PROPERTY(bool animationEnabled MEMBER animationEnabled_ NOTIFY displayChanged)
    Q_PROPERTY(bool forcesVisible MEMBER forcesVisible_ NOTIFY displayChanged)
    Q_PROPERTY(bool resultantVisible MEMBER resultantVisible_ NOTIFY displayChanged)
    Q_PROPERTY(bool sliceVisible MEMBER sliceVisible_ NOTIFY displayChanged)
    Q_PROPERTY(bool sliceOnly MEMBER sliceOnly_ NOTIFY displayChanged)
    Q_PROPERTY(SlicePlane slicePlane MEMBER slicePlane_ NOTIFY displayChanged)
    Q_PROPERTY(double sliceOffset MEMBER sliceOffset_ NOTIFY displayChanged)

  public:
    enum Shape
    {
        Sphere = static_cast<int>(flow::Shape::Sphere),
        Cube = static_cast<int>(flow::Shape::Cube),
        Box = static_cast<int>(flow::Shape::Box),
        Stl = static_cast<int>(flow::Shape::Stl)
    };
    Q_ENUM(Shape)

    enum LineColor
    {
        Uniform = static_cast<int>(Display::Color::Uniform),
        Vorticity = static_cast<int>(Display::Color::Vorticity),
        Pressure = static_cast<int>(Display::Color::Pressure),
        PressureCoefficient = static_cast<int>(Display::Color::PressureCoefficient),
        Speed = static_cast<int>(Display::Color::Speed)
    };
    Q_ENUM(LineColor)

    enum SlicePlane : int
    {
        XY = static_cast<int>(flow::SlicePlane::XY),
        XZ = static_cast<int>(flow::SlicePlane::XZ),
        YZ = static_cast<int>(flow::SlicePlane::YZ)
    };
    Q_ENUM(SlicePlane)

    enum GridMode
    {
        UniformGrid,
        LocalRefinement
    };
    Q_ENUM(GridMode)

    enum SweepAxis : int
    {
        Elevation = static_cast<int>(flow::SweepAxis::Elevation),
        Azimuth = static_cast<int>(flow::SweepAxis::Azimuth)
    };
    Q_ENUM(SweepAxis)

    // Call before constructing QGuiApplication so Qt Quick and VTK share the same OpenGL format.
    static void configureGraphics();

    explicit FlowView(QQuickItem* parent = nullptr);
    ~FlowView() override;

    // Density in kg/m^3 and default tunnel dimensions in model lengths.
    double airDensity() const noexcept { return flow::airDensity; }
    int tunnelLength() const noexcept { return flow::TunnelSize{}.length; }
    int tunnelWidth() const noexcept { return flow::TunnelSize{}.width; }
    bool running() const noexcept { return running_; }
    int progress() const noexcept { return progress_; }
    QString error() const { return error_; }
    bool stlResolutionWarning() const noexcept { return stlResolutionWarning_; }
    QVariantMap result() const { return result_; }
    bool hasLines() const noexcept { return snapshot_.hasLines(); }
    bool studying() const noexcept { return studying_; }
    int studyResolution() const noexcept { return studyResolution_; }
    int studyProgress() const noexcept { return studyProgress_; }
    QString studyError() const { return studyError_; }
    [[nodiscard]] QVariantMap gridStudy() const;
    bool sweeping() const noexcept { return sweeping_; }
    int angleProgress() const noexcept { return angleProgress_; }
    QString angleError() const { return angleError_; }
    [[nodiscard]] QVariantMap angleStudy() const;
    bool hasBaseline() const noexcept { return baseline_.has_value(); }
    bool validating() const noexcept { return validating_; }
    int validationProgress() const noexcept { return validationProgress_; }
    QString validationError() const { return validationError_; }
    double validationTolerance() const noexcept { return flow::SphereComparison::tolerance; }
    [[nodiscard]] QVariantList validationRows() const;

    // Replaces the active run. Dimensions are in mm, speed in m/s and angles in degrees.
    // maxExtraWindows caps extensions in intervals of about one body length of travel.
    Q_INVOKABLE void simulate(int shape, const QUrl& file, double xMm, double yMm, double zMm, double speed,
                              double azimuth, double elevation, int resolution, GridMode mode = UniformGrid,
                              int maxExtraWindows = 0);
    Q_INVOKABLE void cancel();
    // On-demand snapshot of the completed run in seconds and newtons. Empty without samples.
    [[nodiscard]] Q_INVOKABLE QVariantMap forceSeries() const;
    [[nodiscard]] Q_INVOKABLE bool saveForceHistory(const QUrl& file) const;
    // Compare three increasing resolutions after a positive-speed run. Keep its scene and history.
    Q_INVOKABLE void startGridStudy(const QList<int>& resolutions);
    Q_INVOKABLE void cancelGridStudy();
    [[nodiscard]] Q_INVOKABLE bool saveGridStudy(const QUrl& file) const;
    // Inclusive range in whole degrees, fixed area in m². An unchanged partial sweep resumes in place.
    [[nodiscard]] Q_INVOKABLE int angleCount(SweepAxis axis, int first, int last, int step,
                                             double area) const;
    Q_INVOKABLE void startAngleStudy(SweepAxis axis, int first, int last, int step, double area);
    Q_INVOKABLE void cancelAngleStudy();
    [[nodiscard]] Q_INVOKABLE bool saveAngleStudy(const QUrl& file) const;
    // Pin the completed run and published sweep points for this session. Zero uses A's projection in m².
    [[nodiscard]] Q_INVOKABLE bool pinBaseline(double referenceArea);
    Q_INVOKABLE void clearBaseline();
    // On-demand scalar comparison against the current positive-speed result.
    [[nodiscard]] Q_INVOKABLE QVariantMap comparison() const;
    [[nodiscard]] Q_INVOKABLE bool saveComparison(const QUrl& file) const;
    // Independent sphere cases. Resume from the first unfinished case after cancellation.
    Q_INVOKABLE void startValidation();
    Q_INVOKABLE void cancelValidation();
    [[nodiscard]] Q_INVOKABLE bool saveValidation(const QUrl& file) const;
    Q_INVOKABLE void advanceFlow(double seconds);
    Q_INVOKABLE void camera(int view);
    // Normalized viewport coordinates. Only the latest request for the current slice is delivered.
    Q_INVOKABLE void probeSlice(double x, double y);

  signals:
    void statusChanged();
    void angleStudyChanged();
    void baselineChanged();
    void validationRowsChanged();
    void displayChanged();
    void sliceProbed(const QVariantMap& values);

  protected:
    bool event(QEvent* event) override;
    vtkUserData initializeVTK(vtkRenderWindow* window) override;

  private:
    [[nodiscard]] Display displayOptions() const noexcept;
    void present(Snapshot snapshot);
    // Returns whether the caller needs to notify angleStudyChanged after the transition.
    [[nodiscard]] bool clearRun();
    void clearStudy();
    [[nodiscard]] bool canCompare() const noexcept;
    [[nodiscard]] flow::RunSnapshot currentRun() const;
    // Apply on the GUI thread only if the originating job is still current.
    // The update owns its inputs and emits the notifications for the values it changes.
    void post(std::stop_token stop, std::function<void()> update);
    void calculate(const flow::Settings& settings, std::stop_token stop);

    QThreadPool pool_;
    std::stop_source cancellation_;
    Snapshot snapshot_;
    bool linesVisible_ = true;
    LineColor lineColor_ = Vorticity;
    bool gridVisible_ = true;
    bool animationEnabled_ = true;
    bool forcesVisible_ = true;
    bool resultantVisible_ = false;
    bool sliceVisible_ = false;
    bool sliceOnly_ = false;
    SlicePlane slicePlane_ = XZ;
    double sliceOffset_ = 0;
    std::uint64_t probeRequest_ = 0;
    double flowPhase_ = 0;
    double playbackRate_ = 0;
    bool running_ = false;
    bool stlResolutionWarning_ = false;
    int progress_ = 0;
    int cameraView_ = 0;
    QString error_;
    QVariantMap result_;
    std::vector<flow::ForceSample> forceHistory_;
    std::optional<flow::GridStudyInput> studyInput_;
    std::optional<flow::GridStudy> study_;
    bool studying_ = false;
    int studyResolution_ = 0;
    int studyProgress_ = 0;
    QString studyError_;
    std::optional<flow::AngleSweep> angleSweep_;
    std::vector<flow::AngleSample> angleRows_;
    bool sweeping_ = false;
    int angleProgress_ = 0;
    QString angleError_;
    // Independent of the active job. No fields, surfaces or worker state are retained.
    std::optional<flow::RunSnapshot> baseline_;
    double baselineArea_ = 0;
    std::vector<flow::SphereComparison> validation_;
    bool validating_ = false;
    int validationProgress_ = 0;
    QString validationError_;
};
