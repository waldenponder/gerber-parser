#include "plotter.h"
#include "gerber/gerber_layer.h"
#include "gerber/gerber_primitive.h"
#include "gerber_parser/aperture/aperture.h"
#include "log/log.h"

#include <array>
#include <cmath>

constexpr double kPi = 3.141592653589793238463;

Plotter::Plotter(GerberLayer &layer, std::shared_ptr<Plotter> old_plotter)
    : layer_(layer) {
  x_ = y_ = i_ = j_ = 0.0;
  multi_quadrant_ = false;

  exposure_ = geOff;
  interpolation_ = giLinear;

  if (old_plotter) {
    exposure_ = old_plotter->exposure_;
    multi_quadrant_ = old_plotter->multi_quadrant_;
    interpolation_ = old_plotter->interpolation_;
    current_aperture_ = old_plotter->current_aperture_;

    pre_x_ = old_plotter->pre_x_;
    pre_y_ = old_plotter->pre_y_;
    x_ = old_plotter->x_;
    y_ = old_plotter->y_;

    drawing_line_ = old_plotter->drawing_line_;
  }
}

Plotter::~Plotter() {
  delete outline_;
  delete stroke_;
}

void Plotter::OutlineBegin(unsigned line_number) {
  exposure_ = geOff;
  Move(line_number);
  outline_ = new Outline();
  outline_->sourceLine = line_number;
  outline_->objectAttributes = attributes.object;
  outline_->regionAttributes = attributes.aperture;
}

void Plotter::OutlineEnd(unsigned line_number) {
  exposure_ = geOff;
  Move(line_number);
  layer_.Add(outline_);
  outline_ = nullptr;
}

void Plotter::Do(unsigned line_number) {
  switch (exposure_) {
    case geOn:
      DrawLine(line_number);
      break;

    case geOff:
      Move(line_number);
      break;

    case geFlash:
      Move(line_number);
      DrawFlash(line_number);
      exposure_ = geOff;
      break;

    default:
      break;
  }

  i_ = j_ = 0.0;
}

void Plotter::ApertureSelect(Aperture *aperture, unsigned line_number) {
  exposure_ = geOff;
  Move(line_number);
  current_aperture_ = aperture;
}

void Plotter::Move(unsigned line_number) {
  if (drawing_line_) {
    if (outline_) {
      if (first_x_ != pre_x_ || first_y_ != pre_y_) {
        Log::log_ << "Line " << line_number
                  << " - Warning: Deprecated feature: Open contours";
      }
    } else {
      layer_.Add(stroke_);
      stroke_ = nullptr;
    }
  }

  drawing_line_ = false;

  first_x_ = UnitType::Get_mm(x_, layer_.unit_);
  first_y_ = UnitType::Get_mm(y_, layer_.unit_);
  pre_x_ = first_x_;
  pre_y_ = first_y_;
}

void Plotter::DrawLine(unsigned line) {
  if (!multi_quadrant_ &&
      (interpolation_ == giClockwiseCircular || interpolation_ == giCounterclockwiseCircular)) {
    if (i_ < 0 || j_ < 0 || (i_ == 0 && j_ == 0)) {
      invalidArc = true;
      return;
    }
    // A coincident G74 endpoint denotes a zero-degree arc, unlike G75.
    if (std::hypot(UnitType::Get_mm(x_, layer_.unit_) - pre_x_,
                   UnitType::Get_mm(y_, layer_.unit_) - pre_y_) < 0.5e-6) return;
  }
  if (!drawing_line_) {
    if (current_aperture_ && !outline_) {
      const auto bound_box = current_aperture_->BBox();
      layer_.bound_box_.Update(
          pre_x_ + bound_box.Left(), pre_x_ + bound_box.Right(),
          pre_y_ + bound_box.Top(), pre_y_ + bound_box.Bottom());
    } else {
      layer_.bound_box_.Update(pre_x_, pre_x_, pre_y_, pre_y_);
    }

    auto tmp = new Composite::BeginLineItem(pre_x_, pre_y_);

    if (outline_) {
      outline_->items_.emplace_back(tmp);
    } else {
      stroke_ = new Stroke(current_aperture_);
      stroke_->sourceLine = line;
      stroke_->objectAttributes = attributes.object;
      stroke_->items_.emplace_back(tmp);
    }

    tmp->start_ = std::make_pair(pre_x_, pre_y_);
    tmp->end_ = tmp->start_;
  } else {
    if (pre_x_ == UnitType::Get_mm(x_, layer_.unit_) &&
        pre_y_ == UnitType::Get_mm(y_, layer_.unit_) && i_ == 0.0 &&
        j_ == 0.0 && interpolation_ == giLinear) {
      return;
    }
  }
  drawing_line_ = true;

  switch (interpolation_) {
    case giLinear: {
      auto tmp = new Composite::LineItem(UnitType::Get_mm(x_, layer_.unit_),
                              UnitType::Get_mm(y_, layer_.unit_));

      if (outline_) {
        outline_->items_.emplace_back(tmp);
      } else {
        stroke_->items_.emplace_back(tmp);
      }

      tmp->start_ = std::make_pair(UnitType::Get_mm(x_, layer_.unit_),
                                   UnitType::Get_mm(y_, layer_.unit_));
      tmp->end_ = tmp->start_;
      break;
    }
    case giLinear10X: {
      auto tmp =
          new Composite::LineItem(UnitType::Get_mm(x_, layer_.unit_) * 10.0,
                              UnitType::Get_mm(y_, layer_.unit_) * 10.0);

      if (outline_) {
        outline_->items_.emplace_back(tmp);
      } else {
        stroke_->items_.emplace_back(tmp);
      }

      tmp->start_ = std::make_pair(UnitType::Get_mm(x_, layer_.unit_) * 10.0,
                                   UnitType::Get_mm(y_, layer_.unit_) * 10.0);
      tmp->end_ = tmp->start_;
      break;
    }
    case giLinear0_1X: {
      auto tmp = new Composite::LineItem(UnitType::Get_mm(x_, layer_.unit_) * 0.1,
                              UnitType::Get_mm(y_, layer_.unit_) * 0.1);

      if (outline_) {
        outline_->items_.emplace_back(tmp);
      } else {
        stroke_->items_.emplace_back(tmp);
      }

      tmp->start_ = std::make_pair(UnitType::Get_mm(x_, layer_.unit_) * 0.1,
                                   UnitType::Get_mm(y_, layer_.unit_) * 0.1);
      tmp->end_ = tmp->start_;
      break;
    }
    case giLinear0_01X: {
      auto tmp =
          new Composite::LineItem(UnitType::Get_mm(x_, layer_.unit_) * 0.01,
                              UnitType::Get_mm(y_, layer_.unit_) * 0.01);

      if (outline_) {
        outline_->items_.emplace_back(tmp);
      } else {
        stroke_->items_.emplace_back(tmp);
      }

      tmp->start_ = std::make_pair(UnitType::Get_mm(x_, layer_.unit_) * 0.01,
                                   UnitType::Get_mm(y_, layer_.unit_) * 0.01);
      tmp->end_ = tmp->start_;
      break;
    }
    case giClockwiseCircular:
    case giCounterclockwiseCircular: {
      DrawArc();
      break;
    }
    default:
      break;
  }

  pre_x_ = UnitType::Get_mm(x_, layer_.unit_);
  pre_y_ = UnitType::Get_mm(y_, layer_.unit_);

  if (current_aperture_ && !outline_) {
    const auto bound_box = current_aperture_->BBox();
    layer_.bound_box_.Update(
        pre_x_ + bound_box.Left(), pre_x_ + bound_box.Right(),
        pre_y_ + bound_box.Top(), pre_y_ + bound_box.Bottom());
  } else {
    layer_.bound_box_.Update(pre_x_, pre_x_, pre_y_, pre_y_);
  }
}

void Plotter::DrawArc() {
  const double endX = UnitType::Get_mm(x_, layer_.unit_);
  const double endY = UnitType::Get_mm(y_, layer_.unit_);
  const double i = UnitType::Get_mm(i_, layer_.unit_);
  const double j = UnitType::Get_mm(j_, layer_.unit_);
  const double radius = std::hypot(i, j);
  const bool full = std::hypot(endX - pre_x_, endY - pre_y_) < 0.5e-6;
  invalidArc = true;
  if (!(radius >= 0.5e-6 && radius < 1e6) || (full && !multi_quadrant_)) return;

  // G74 supplies unsigned offsets. Pick the best legal quadrant, never
  // fall back to a candidate with the wrong direction or a major sweep.
  double best = INFINITY, x3 = 0, y3 = 0, angle = 0;
  for (int k = 0; k < (multi_quadrant_ ? 1 : 4); ++k) {
    const double cx = pre_x_ + (k & 1 ? -i : i);
    const double cy = pre_y_ + (k & 2 ? -j : j);
    const double r = std::hypot(endX - cx, endY - cy);
    const double error = std::abs(r - radius);
    if (r < 0.5e-6 || error >= best || error > 0.005) continue;
    double sweep = full ? (interpolation_ == giClockwiseCircular ? -360. : 360.)
                        : GetAngle(pre_x_ - cx, pre_y_ - cy, endX - cx, endY - cy);
    if (!full && std::abs(sweep) >= 360.) continue;
    if (!multi_quadrant_ && std::abs(sweep) > 90.001) continue;
    best = error;
    x3 = cx;
    y3 = cy;
    angle = sweep;
  }
  if (!std::isfinite(best)) return;
  invalidArc = false;
  const double x1 = pre_x_ - x3, y1 = pre_y_ - y3;
  auto tmp = new Composite::ArcItem(x3, y3, angle);
  if (outline_) {
    outline_->items_.emplace_back(tmp);
  } else {
    stroke_->items_.emplace_back(tmp);
  }

  tmp->hasEndpoint = true;
  tmp->end_.first = pre_x_ = UnitType::Get_mm(x_, layer_.unit_);
  tmp->end_.second = pre_y_ = UnitType::Get_mm(y_, layer_.unit_);

  const auto rad = std::sqrt(x1 * x1 + y1 * y1);
  const auto start_angle = std::atan2(y1, x1);
  const auto end_angle   = start_angle + angle * kPi / 180.0;
  const double a_lo = std::min(start_angle, end_angle);
  const double a_hi = std::max(start_angle, end_angle);

  double left = INFINITY, right = -INFINITY, top = -INFINITY, bottom = INFINITY;
  auto acc = [&](double ang) {
      const double px = x3 + rad * std::cos(ang);
      const double py = y3 + rad * std::sin(ang);
      left = std::min(left, px);  
      right = std::max(right, px);
      bottom = std::min(bottom, py);  
      top = std::max(top, py);
  };
  acc(start_angle); 
  acc(end_angle);
  for (int k = (int)std::floor(a_lo / (kPi / 2)); k <= (int)std::ceil(a_hi / (kPi / 2)); ++k) {
      const double ang = k * (kPi / 2);
      if (ang >= a_lo && ang <= a_hi) acc(ang);
  }

  if (current_aperture_ && !outline_) {
      const auto bb = current_aperture_->BBox();
      left += bb.Left(); 
      right += bb.Right(); 
      top += bb.Top(); 
      bottom += bb.Bottom();
  }
  layer_.bound_box_.Update(left, right, top, bottom);
}

void Plotter::DrawFlash(unsigned line) {
  auto *flash = new Flash(pre_x_, pre_y_, current_aperture_);
  flash->sourceLine = line;
  flash->objectAttributes = attributes.object;
  layer_.Add(flash);

  if (current_aperture_) {
    const auto bound_box = current_aperture_->BBox();
    layer_.bound_box_.Update(
        pre_x_ + bound_box.Left(), pre_x_ + bound_box.Right(),
        pre_y_ + bound_box.Top(), pre_y_ + bound_box.Bottom());
  }
}

double Plotter::GetAngle(double x1, double y1,  // Start, relative to center
                         double x2, double y2   // End, relative to center
) {
  double a =
      (std::atan2(y2, x2) - std::atan2(y1, x1)) * 180.0 / kPi;  // [-360; 360]

  if (interpolation_ == giClockwiseCircular) {
    if (a >= 0.) a -= 360.;
  } else if (a <= 0.) {
    a += 360.;
  }
  return a;
}
