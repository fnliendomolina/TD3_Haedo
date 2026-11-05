#include <immintrin.h>
#include "audio_fx.h"

const float h[TAPS] = {
    // Coeficientes del filtro FIR (TAPS = 64)
    // Fila 1 (0-7)
     0.00120621f,  0.00131364f,  0.00150133f,  0.00177982f, 
     0.00215831f,  0.00264445f,  0.00324409f,  0.00396109f, 
    // Fila 2 (8-15)
     0.00479718f,  0.00575186f,  0.00682230f,  0.00800330f,
     0.00928738f,  0.01066478f,  0.01212362f,  0.01365003f, 
    // Fila 3 (16-23)
     0.01522836f,  0.01684145f,  0.01847084f,  0.02009716f, 
     0.02170037f,  0.02326016f,  0.02475630f,  0.02616896f, 
    // Fila 4 (24-31)
     0.02747911f,  0.02866884f,  0.02972166f,  0.03062286f,
     0.03135972f,  0.03192178f,  0.03230103f,  0.03249202f, // Coeficiente central/pico
    // Fila 5 (32-39, Simetría)
     0.03249202f,  0.03230103f,  0.03192178f,  0.03135972f,
     0.03062286f,  0.02972166f,  0.02866884f,  0.02747911f,
    // Fila 6 (40-47, Simetría)
     0.02616896f,  0.02475630f,  0.02326016f,  0.02170037f,
     0.02009716f,  0.01847084f,  0.01684145f,  0.01522836f,
    // Fila 7 (48-55, Simetría)
     0.01365003f,  0.01212362f,  0.01066478f,  0.00928738f,
     0.00800330f,  0.00682230f,  0.00575186f,  0.00479718f,
    // Fila 8 (56-63, Simetría)
     0.00396109f,  0.00324409f,  0.00264445f,  0.00215831f,
     0.00177982f,  0.00150133f,  0.00131364f,  0.00120621f
};

void fir_low_pass(uint8_t *in, uint8_t *out, int len, const float *h)
{
    // El 'len' es el número de BYTES. 
    // Como son 2 canales (L/R) de 1 byte (8 bits), el número de muestras (pares L/R) es len / 2.
    // El número de muestras POR CANAL es len / 2.
    int num_samples_pair = len / 2; 
    
    // El procesamiento es directo: la salida 'out' es del mismo tamaño que 'in' (len).
    // El lazo exterior es sobre las muestras del archivo:
    for (int n = 0; n < num_samples_pair; ++n) {
        
        // n es el índice de pares de muestras.
        // n_byte es el índice del byte en el buffer in/out.
        int n_byte = n * 2; 

        // Extracción de la ventana de muestras y conversión a float centrado en 0
        
        float x_L[TAPS]; // Ventana de muestras del canal Izquierdo (float, centrado en 0)
        float x_R[TAPS]; // Ventana de muestras del canal Derecho (float, centrado en 0)
        
        // Llenar las ventanas. Solo tomamos TAPS muestras hacia atrás.
        // k es el índice del filtro (tap), que va de 0 a TAPS-1.
        for (int k = 0; k < TAPS; ++k) {
            
            // Índice de bytes de la muestra de entrada x[n-k]
            int sample_idx_byte_L = n_byte - (k * 2);
            int sample_idx_byte_R = n_byte - (k * 2) + 1;

            // Si el índice está fuera del buffer (caso de borde del chunk o inicio real):
            if (sample_idx_byte_L < 0) {
                x_L[k] = 0.0f; // Asume 0 (silencio) para muestras no disponibles
            } else {
                // Muestra L: in[idx L] - 128.0f
                x_L[k] = (float)in[sample_idx_byte_L] - 128.0f; 
            }

            if (sample_idx_byte_R < 0) {
                x_R[k] = 0.0f; // Asume 0 (silencio)
            } else {
                // Muestra R: in[idx R] - 128.0f
                x_R[k] = (float)in[sample_idx_byte_R] - 128.0f; 
            }
        }

        // Convolución FIR Acelerada por SSE (para ambos canales)
        __m128 sum_L = _mm_setzero_ps(); // Acumulador para el canal Izquierdo
        __m128 sum_R = _mm_setzero_ps(); // Acumulador para el canal Derecho
        
        // Lazo principal con SSE. Se procesan 4 taps a la vez.
        // K es el índice del filtro (tap).
        int K;
        for (K = 0; K < (TAPS & ~3); K += 4) { // TAPS & ~3 es el mayor múltiplo de 4 <= TAPS
            
            // Cargar 4 coeficientes del filtro (h[K], h[K+1], h[K+2], h[K+3])
            __m128 h_vec = _mm_loadu_ps(&h[K]); // loadu: Unaligned load (safe, pero load más lento)

            // Cargar 4 muestras de la ventana de entrada de cada canal
            __m128 x_L_vec = _mm_loadu_ps(&x_L[K]);
            __m128 x_R_vec = _mm_loadu_ps(&x_R[K]);
            
            // Multiplicación: h * x_L (4 productos)
            __m128 prod_L = _mm_mul_ps(h_vec, x_L_vec);
            // Multiplicación: h * x_R (4 productos)
            __m128 prod_R = _mm_mul_ps(h_vec, x_R_vec);
            
            // Suma de los 4 productos al acumulador (sum_L += prod_L)
            sum_L = _mm_add_ps(sum_L, prod_L);
            // Suma de los 4 productos al acumulador (sum_R += prod_R)
            sum_R = _mm_add_ps(sum_R, prod_R);
        }
        
        // Suma final horizontal de los 4 elementos en cada vector SSE (sum_L y sum_R)
        // Se usa una técnica de "shuffle y add" para sumar los 4 floats de __m128
        // Suma para el canal Izquierdo:
        __m128 shuf_L = _mm_shuffle_ps(sum_L, sum_L, _MM_SHUFFLE(2, 3, 0, 1)); // (c d a b)
        sum_L = _mm_add_ps(sum_L, shuf_L);                                   // (a+b c+d a+b c+d)
        shuf_L = _mm_shuffle_ps(sum_L, sum_L, _MM_SHUFFLE(1, 1, 1, 1)); // (c+d c+d c+d c+d)
        sum_L = _mm_add_ss(sum_L, shuf_L);                                   // (a+b+c+d ...)
        float y_L = _mm_cvtss_f32(sum_L); // Extrae el resultado final (y[n]_L)
        
        // Suma para el canal Derecho:
        __m128 shuf_R = _mm_shuffle_ps(sum_R, sum_R, _MM_SHUFFLE(2, 3, 0, 1)); 
        sum_R = _mm_add_ps(sum_R, shuf_R);
        shuf_R = _mm_shuffle_ps(sum_R, sum_R, _MM_SHUFFLE(1, 1, 1, 1)); 
        sum_R = _mm_add_ss(sum_R, shuf_R);
        float y_R = _mm_cvtss_f32(sum_R); // Extrae el resultado final (y[n]_R)
        
        // Si TAPS no es múltiplo de 4, hay 1, 2 o 3 taps restantes.
        for (; K < TAPS; ++K) {
            y_L += h[K] * x_L[K];
            y_R += h[K] * x_R[K];
        }
        
        // y[n] = y_float + 128.0f
        // Se aplica saturación para evitar overflow de 8 bits.
        float final_L = y_L + 128.0f;
        float final_R = y_R + 128.0f;

        // Saturación y conversión:
        uint8_t out_L;
        if (final_L >= 255.0f) out_L = 255;
        else if (final_L <= 0.0f) out_L = 0;
        else out_L = (uint8_t)(final_L + 0.5f); // +0.5f para redondeo
        uint8_t out_R;
        if (final_R >= 255.0f) out_R = 255;
        else if (final_R <= 0.0f) out_R = 0;
        else out_R = (uint8_t)(final_R + 0.5f); // +0.5f para redondeo
        
        //Escritura del resultado al buffer de salida
        out[n_byte]     = out_L; // Canal L
        out[n_byte + 1] = out_R; // Canal R
    }
}