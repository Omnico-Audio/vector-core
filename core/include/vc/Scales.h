// Scale-step pitch: amounts count scale degrees, not semitones. Chords work as
// scales (in Major chord, 1 step = major third, 2 = fifth, 3 = octave).
#pragma once

namespace vc
{
    enum class Scale : int
    {
        Chromatic = 0, Major, Minor, Dorian, MajorPentatonic, MinorPentatonic,
        MajorChord, MinorChord, Sus4, Fifths, Octaves, Count
    };

    constexpr int kNumScales = int (Scale::Count);
    constexpr const char* kScaleNames[kNumScales] = {
        "Chromatic", "Major", "Minor", "Dorian", "Major pentatonic", "Minor pentatonic",
        "Major chord", "Minor chord", "Sus4 chord", "Fifths", "Octaves"
    };

    struct ScaleDef { int size; int degrees[12]; };
    constexpr ScaleDef kScales[kNumScales] = {
        { 12, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
        { 7,  { 0, 2, 4, 5, 7, 9, 11 } },
        { 7,  { 0, 2, 3, 5, 7, 8, 10 } },
        { 7,  { 0, 2, 3, 5, 7, 9, 10 } },
        { 5,  { 0, 2, 4, 7, 9 } },
        { 5,  { 0, 3, 5, 7, 10 } },
        { 3,  { 0, 4, 7 } },
        { 3,  { 0, 3, 7 } },
        { 3,  { 0, 5, 7 } },
        { 2,  { 0, 7 } },
        { 1,  { 0 } },
    };

    // Semitones for a number of scale steps above (or below, if negative) the root.
    constexpr int scaleStepsToSemitones (int scale, int steps) noexcept
    {
        if (scale < 0 || scale >= kNumScales) scale = 0;
        const ScaleDef& s = kScales[scale];
        int octave = steps / s.size, degree = steps % s.size;
        if (degree < 0) { degree += s.size; --octave; }
        return octave * 12 + s.degrees[degree];
    }

    static_assert (scaleStepsToSemitones (int (Scale::MajorChord), 1) == 4, "major third");
    static_assert (scaleStepsToSemitones (int (Scale::MajorChord), 2) == 7, "fifth");
    static_assert (scaleStepsToSemitones (int (Scale::MajorChord), 3) == 12, "octave");
    static_assert (scaleStepsToSemitones (int (Scale::Major), -1) == -1, "leading tone below");
    static_assert (scaleStepsToSemitones (int (Scale::Fifths), 3) == 19, "octave + fifth");

    // Speed ratios for gear-linked modulators, written as "cycles : master cycles".
    constexpr int kNumRatios = 15;
    constexpr double kRatioSpeed[kNumRatios] = {
        0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 0.75, 1.0, 1.25, 4.0 / 3.0, 1.5, 5.0 / 3.0, 1.75, 2.0, 3.0, 4.0, 5.0
    };
    constexpr const char* kRatioNames[kNumRatios] = {
        "1:4", "1:3", "1:2", "2:3", "3:4", "1:1", "5:4", "4:3", "3:2", "5:3", "7:4", "2:1", "3:1", "4:1", "5:1"
    };

    // Gear scale: multiplies every linked modulator's speed together.
    constexpr int kNumGearScales = 9;
    constexpr double kGearScale[kNumGearScales] = { 0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 1.0, 1.5, 2.0, 3.0, 4.0 };
    constexpr const char* kGearScaleNames[kNumGearScales] = { "x1/4", "x1/3", "x1/2", "x2/3", "x1", "x3/2", "x2", "x3", "x4" };
}
