#include <immintrin.h>
#include <string.h>
#include "audio_fx.h"

void delay(const uint8_t *in, uint8_t *out, int len, int delay_bytes)
{
    // Búfer circular estático para mantener el estado entre llamadas
    static uint8_t delay_buffer[DELAY_BUFFER_SIZE];
    static int idx = 0; // Índice de escritura actual en el búfer

    // Chequeo básico del retardo
    if (delay_bytes <= 0 || delay_bytes >= DELAY_BUFFER_SIZE) {
        // Retardo inválido: simplemente copia la señal sin retardo (y actualiza buffer)
        memcpy(out, in, len);
        idx = (idx + len) % DELAY_BUFFER_SIZE;
        return;
    }

    // El procesamiento se realiza en bloques de 16 bytes (tamaño de __m128i)
    int i;
    for (i = 0; i < (len & ~15); i += 16) // Bucle principal SSE (múltiplos de 16)
    {
        // 1. Cargar el bloque actual de la señal de entrada (x)
        __m128i x = _mm_loadu_si128((__m128i*)&in[i]);

        // 2. Calcular la posición de lectura en el buffer circular
        // Posición: (Índice actual + Offset - Retardo + Tamaño) % Tamaño
        int read_pos = (idx + i - delay_bytes + DELAY_BUFFER_SIZE) % DELAY_BUFFER_SIZE;
        
        // 3. Cargar el bloque de la señal retardada (y[n] = x[n-d])
        // El vector 'delayed' contiene las 16 muestras retardadas.
        __m128i y = _mm_loadu_si128((__m128i*)&delay_buffer[read_pos]);
        
        // 4. Guardar el resultado retardado en el buffer de salida
        _mm_storeu_si128((__m128i*)&out[i], y);

        // 5. Actualizar el buffer circular (almacenar la entrada actual para el futuro)
        _mm_storeu_si128((__m128i*)&delay_buffer[(idx + i) % DELAY_BUFFER_SIZE], x);
    }
    
    // --- Manejo de la Cola (Tail Loop) para los bytes restantes ---
    
    for (; i < len; ++i) {
        // Posición de lectura (delayed sample)
        int read_pos = (idx + i - delay_bytes + DELAY_BUFFER_SIZE) % DELAY_BUFFER_SIZE;
        
        // Retardo Puro (Escalar): y[n] = x[n-d]
        uint8_t delayed_sample = delay_buffer[read_pos];
        
        // Guardar resultado
        out[i] = delayed_sample; 
        
        // Actualizar el buffer con la entrada actual
        delay_buffer[(idx + i) % DELAY_BUFFER_SIZE] = in[i];
    }

    // Actualizar el índice de escritura para la próxima llamada
    idx = (idx + len) % DELAY_BUFFER_SIZE;
}