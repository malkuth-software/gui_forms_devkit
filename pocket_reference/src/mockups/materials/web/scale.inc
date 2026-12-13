// A four-sample cubic, at the original device phase for every patch.
Transfer::~Transfer() = default;
void Transfer::axis(std::vector<Sample>& out, int source, int target) {
    out.resize(target);
    for (int i = 0; i < target; ++i) {
        const float pos = (i + .5f) * source / target - .5f;
        const int base = int(std::floor(pos));
        const float t = pos - base, s = 1 - t;
        const float weights[]{-.5f * t * s * s, 1 - t * t * (2.5f - 1.5f * t), 1 - s * s * (2.5f - 1.5f * s),
                              -.5f * s * t * t};
        Sample sample{std::clamp(base - 1, 0, source - 4), {}};
        for (int k = 0; k < 4; ++k) {
            sample.weight[std::clamp(base + k - 1, 0, source - 1) - sample.start] += weights[k];
        }
        out[i] = sample;
    }
}
Color Transfer::filter(const Color* at, int step, const Sample& s) {
    Color out = 0xff000000;
    for (int offset = 0; offset < 24; offset += 8) {
        float channel = .5f;
        for (int k = 0; k < 4; ++k) {
            channel += s.weight[k] * float((at[k * step] >> offset) & 255);
        }
        out |= Color(std::clamp(int(channel), 0, 255)) << offset;
    }
    return out;
}
