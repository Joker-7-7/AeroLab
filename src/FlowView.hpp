#pragma once

#include "Scene.hpp"
#include <QQuickVTKItem.h>

#include <QThreadPool>
#include <QUrl>
#include <QVariantMap>

class FlowView : public QQuickVTKItem
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    Q_PROPERTY(int progress READ progress NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(bool stlResolutionWarning READ stlResolutionWarning NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap result READ result NOTIFY statusChanged)
    Q_PROPERTY(bool hasLines READ hasLines NOTIFY statusChanged)

  public:
    enum LineColor
    {
        Uniform,
        Vorticity,
        Pressure,
        PressureCoefficient
    };
    Q_ENUM(LineColor)

    explicit FlowView(QQuickItem* parent = nullptr);
    ~FlowView() override;

    bool running() const { return running_; }
    int progress() const { return progress_; }
    QString error() const { return error_; }
    bool stlResolutionWarning() const { return stlResolutionWarning_; }
    QVariantMap result() const { return result_; }
    bool hasLines() const { return snapshot_.hasLines(); }

    Q_INVOKABLE void simulate(int shape, const QUrl& file, double xMm, double yMm, double zMm, double speed,
                              double azimuth, double elevation, int resolution, bool refine = false);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool saveForceHistory(const QUrl& file) const;
    Q_INVOKABLE void setDisplay(bool lines, LineColor color, bool grid, bool animated = true,
                                bool forces = true, bool resultant = false);
    Q_INVOKABLE void advanceFlow(double seconds);
    Q_INVOKABLE void camera(int view);

  signals:
    void statusChanged();

  protected:
    bool event(QEvent* event) override;
    vtkUserData initializeVTK(vtkRenderWindow* window) override;

  private:
    void present(Snapshot snapshot);
    void calculate(const flow::Settings& settings, std::stop_token stop);

    QThreadPool pool_;
    std::stop_source cancellation_;
    Snapshot snapshot_;
    Display display_;
    double flowPhase_ = 0;
    double playbackRate_ = 0;
    bool running_ = false;
    bool stlResolutionWarning_ = false;
    int progress_ = 0;
    int cameraView_ = 0;
    QString error_;
    QVariantMap result_;
    std::vector<flow::ForceSample> forceHistory_;
};
