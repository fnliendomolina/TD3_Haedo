#ifndef AUDIO_FX_H
#define AUDIO_FX_H

#include <stdint.h> // Necesario para los tipos uint8_t

// Definición del tamaño del filtro 
#define TAPS 64
#define ECO_DELAY_BUFFER_SIZE 65536
#define DELAY_BUFFER_SIZE (1024 * 256)

// Declaración de prototipos de funciones
void echo(uint8_t *in, uint8_t *out, int len, float alpha, int delay);
void delay(const uint8_t *in, uint8_t *out, int len, int delay_bytes);
void fir_low_pass(uint8_t *in, uint8_t *out, int len, const float *h);

// Estructura del encabezado WAV estándar de 8 bits estéreo
#pragma pack(push, 1)
typedef struct {
    char riff_id[4];
    uint32_t riff_size;
    char wave_id[4];
    char fmt_id[4];
    uint32_t fmt_size;
    uint16_t audio_format;
    uint16_t num_channels;
    uint32_t sample_rate;
    uint32_t byte_rate;
    uint16_t block_align;
    uint16_t bits_per_sample;
    char data_id[4];
    uint32_t data_size;
} wav_header_t;
#pragma pack(pop)

// DECLARACIÓN de la matriz de coeficientes para el low pass filter 
extern const float h[TAPS];

#endif /* AUDIO_FX_H */
