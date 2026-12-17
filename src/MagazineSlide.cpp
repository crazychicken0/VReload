#include "MagazineSlide.h"

#include <algorithm>
#include <cmath>

namespace vreload
{
    MagazineSlide::MagazineSlide(const Point& out, const float length, const Tuning tuning)
        : _out(out),
          _length((std::max)(length, 0.0f)),
          _tuning(tuning)
    {
        const float norm = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
        if (norm > 1e-6f) {
            for (auto& v : _out) {
                v /= norm;
            }
        } else {
            _out = { 0.0f, 0.0f, -1.0f };
        }
    }

    MagazineSlide::Result MagazineSlide::update(const Point& offsetFromSeat)
    {
        const float along = offsetFromSeat[0] * _out[0] + offsetFromSeat[1] * _out[1] + offsetFromSeat[2] * _out[2];
        float offLine = 0.0f;
        for (int i = 0; i < 3; ++i) {
            const float d = offsetFromSeat[i] - _out[i] * along;
            offLine += d * d;
        }
        offLine = std::sqrt(offLine);

        if (!_on) {
            // locks on near the line, from its open end up to the seat (not from inside the gun past the seat)
            if (offLine < _tuning.captureRadius && along >= -_tuning.captureRadius && along <= _length + _tuning.captureRadius) {
                _on = true;
            } else {
                return Result::Free;
            }
        } else if (offLine > _tuning.releaseRadius || along > _length + _tuning.overshoot) {
            reset();
            return Result::Free;
        }
        _along = std::clamp(along, 0.0f, _length);
        return _along <= _tuning.seatDistance ? Result::Seated : Result::Sliding;
    }
}
