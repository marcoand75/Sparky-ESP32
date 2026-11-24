// PNGdec ships an ESP32-S3 assembly optimiser that includes a header of ESP-DSP.
// This firmware does not use ESP-DSP, so the header is stubbed out: the assembly
// file is then compiled to nothing (see the #if in s3_simd_rgb565.S) and the plain
// C path is used.
#ifndef DSPS_FFT2R_PLATFORM_H
#define DSPS_FFT2R_PLATFORM_H
#define dsps_fft2r_sc16_aes3_enabled 0
#endif
