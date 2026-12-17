#include "ReloadPath.h"

#include <algorithm>
#include <cmath>

namespace
{
    using Point = vreload::ReloadPath::Point;

    float distanceBetween(const Point& a, const Point& b)
    {
        const float dx = a[0] - b[0];
        const float dy = a[1] - b[1];
        const float dz = a[2] - b[2];
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }
}

namespace vreload
{
    ReloadPath::ReloadPath(std::vector<Point> points)
        : _points(std::move(points))
    {
        _cumulative.reserve(_points.size());
        float total = 0.0f;
        for (std::size_t i = 0; i < _points.size(); ++i) {
            if (i > 0) {
                total += distanceBetween(_points[i - 1], _points[i]);
            }
            _cumulative.push_back(total);
        }
        _length = total;
    }

    ReloadPath::Projection ReloadPath::project(const Point& p, const float from) const
    {
        if (_points.empty()) {
            return {};
        }
        if (_points.size() == 1 || _length <= 0.0f) {
            return { 1.0f, distanceBetween(p, _points.front()) };
        }
        const float fromLength = std::clamp(from, 0.0f, 1.0f) * _length;
        Projection best{ 0.0f, 1e30f };
        for (std::size_t i = 1; i < _points.size(); ++i) {
            const float segStart = _cumulative[i - 1];
            const float segEnd = _cumulative[i];
            if (segEnd < fromLength) {
                continue;
            }
            const auto& a = _points[i - 1];
            const auto& b = _points[i];
            const float segLength = segEnd - segStart;
            float t = 0.0f;
            if (segLength > 1e-6f) {
                t = ((p[0] - a[0]) * (b[0] - a[0]) + (p[1] - a[1]) * (b[1] - a[1]) + (p[2] - a[2]) * (b[2] - a[2])) / (segLength * segLength);
                t = std::clamp(t, 0.0f, 1.0f);
            }
            // never before `from`
            if (segStart + t * segLength < fromLength) {
                t = segLength > 1e-6f ? (fromLength - segStart) / segLength : 1.0f;
            }
            const Point q{ a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t };
            const float d = distanceBetween(p, q);
            if (d < best.distance) {
                best = { (segStart + t * segLength) / _length, d };
            }
        }
        return best;
    }

    ReloadPath::Point ReloadPath::at(const float progress) const
    {
        if (_points.empty()) {
            return {};
        }
        if (_points.size() == 1 || _length <= 0.0f) {
            return _points.front();
        }
        const float target = std::clamp(progress, 0.0f, 1.0f) * _length;
        const auto it = std::lower_bound(_cumulative.begin(), _cumulative.end(), target);
        if (it == _cumulative.begin()) {
            return _points.front();
        }
        if (it == _cumulative.end()) {
            return _points.back();
        }
        const auto i = static_cast<std::size_t>(it - _cumulative.begin());
        const float segLength = _cumulative[i] - _cumulative[i - 1];
        const float t = segLength > 1e-6f ? (target - _cumulative[i - 1]) / segLength : 1.0f;
        const auto& a = _points[i - 1];
        const auto& b = _points[i];
        return { a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t };
    }

    float ReloadPath::timeAt(const float progress) const
    {
        if (_points.size() < 2 || _length <= 0.0f) {
            return std::clamp(progress, 0.0f, 1.0f);
        }
        const float target = std::clamp(progress, 0.0f, 1.0f) * _length;
        const auto it = std::lower_bound(_cumulative.begin(), _cumulative.end(), target);
        if (it == _cumulative.begin()) {
            return 0.0f;
        }
        if (it == _cumulative.end()) {
            return 1.0f;
        }
        const auto i = static_cast<std::size_t>(it - _cumulative.begin());
        const float segLength = _cumulative[i] - _cumulative[i - 1];
        const float t = segLength > 1e-6f ? (target - _cumulative[i - 1]) / segLength : 1.0f;
        return (static_cast<float>(i - 1) + t) / static_cast<float>(_points.size() - 1);
    }

    float ReloadPath::progressWithLengthTravelled(const float length) const
    {
        if (_length <= 0.0f || length >= _length) {
            return 1.0f;
        }
        return (std::max)(0.0f, length) / _length;
    }

    float ReloadPath::progressWithLengthLeft(const float length) const
    {
        if (_length <= 0.0f || length >= _length) {
            return 0.0f;
        }
        return (_length - length) / _length;
    }
}
