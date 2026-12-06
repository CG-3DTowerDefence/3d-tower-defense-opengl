#pragma once

struct PbrSettings {
    bool enabled = false;
    bool diffuse = true;
    bool specular = true;
    bool skybox = true;
    bool calibration = false;
    float sunIntensity = 2.2F;
    float iblIntensity = 0.80F;
    float normalStrength = 1.0F;
    int debugView = 0;
};
