#include <immintrin.h>
#include "audio_fx.h"

// Eco: y[n] = x[n] + α·x[n - d]
void echo(uint8_t *in, uint8_t *out, int len, float alpha, int delay)
{
    static uint8_t delay_buffer[65536];  // buffer circular
    static int idx = 0;

    // convertir alpha (0.0–1.0) a entero 0–255
    int alpha_int = (int)(alpha * 255.0f);

    for (int i = 0; i < len; i += 16)
    {
        // Carga 16 bytes = 8 frames estéreo
        __m128i x = _mm_loadu_si128((__m128i*)&in[i]);

        // Carga la versión retardada de esos mismos 16 bytes
        __m128i delayed = _mm_loadu_si128((__m128i*)&delay_buffer[(idx + i - delay + sizeof(delay_buffer)) % sizeof(delay_buffer)]);

        // Escala el retardo por alpha (0–1 → 0–255)
        __m128i scaled = _mm_mullo_epi16(_mm_unpacklo_epi8(delayed, _mm_setzero_si128()), _mm_set1_epi16(alpha_int));
        scaled = _mm_srli_epi16(scaled, 8); // divide aprox por 256

        // Suma saturada: in + alpha*delayed
        __m128i y = _mm_adds_epu8(x, _mm_packus_epi16(scaled, scaled));

        // Guarda resultado
        _mm_storeu_si128((__m128i*)&out[i], y);

        // Actualiza buffer circular de retardo
        _mm_storeu_si128((__m128i*)&delay_buffer[(idx + i) % sizeof(delay_buffer)], x);
    }
    idx = (idx + len) % sizeof(delay_buffer);
}