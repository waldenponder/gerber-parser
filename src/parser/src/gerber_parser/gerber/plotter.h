#pragma once
#include "gerber/gerber_enums.h"

#include <memory>
#include "gerber_parser/attributes.h"

class Aperture;
class Outline;
class Stroke;
class GerberLayer;

class Plotter
{
public:
    Plotter(GerberLayer &layer, std::shared_ptr<Plotter> old_plotter);
    ~Plotter();
    AttributeState attributes;
    void FinishStroke(unsigned line) { if (stroke_) Move(line); }
    bool InRegion() const { return outline_ != nullptr; }
    bool CanDraw() const { return outline_ || current_aperture_; }
    bool CanFlash() const { return !outline_ && current_aperture_; }

    void OutlineBegin(unsigned line_number);
    void OutlineEnd(unsigned line_number);
    void Do(unsigned line_number);
    void ApertureSelect(Aperture *aperture, unsigned line_number);

    void SetExposure(GERBER_EXPOSURE exposure)
    {
        exposure_ = exposure;
    }

    void SetInterpolation(GERBER_INTERPOLATION interpolation)
    {
        interpolation_ = interpolation;
    }

    double x_, y_, i_, j_;
    bool multi_quadrant_;
    bool invalidArc = false;

private:
    void Move(unsigned line_number);
    void DrawLine(unsigned line);
    void DrawArc();
    void DrawFlash(unsigned line);

    double GetAngle(
        double x1, double y1, // Start, relative to center
        double x2, double y2  // End, relative to center
    );

    GerberLayer &layer_;
    GERBER_EXPOSURE exposure_{geOff};
    GERBER_INTERPOLATION interpolation_{giLinear};

    bool drawing_line_{false};
    double pre_x_{0.0}, pre_y_{0.0};
    double first_x_{0.0}, first_y_{0.0};

    Aperture *current_aperture_ = nullptr;
    Outline *outline_ = nullptr;
    Stroke *stroke_ = nullptr;
};
