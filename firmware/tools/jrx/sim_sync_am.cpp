// Envelope AM vs synchronous AM, airband-like signal in noise.
#include "dsp_sync_am.hpp"
#include <cstdio>
#include <random>
#include <vector>
#include <complex>
using cf = std::complex<float>;
const float FS = 12000, PI = 3.14159265f;

// simple windowed-sinc complex LPF to emulate the 9 kHz channel filter (+-4.5k)
std::vector<float> lpf_taps(float fc, int n) {
    std::vector<float> h(n); float sum = 0;
    for (int i = 0; i < n; i++) { float m = i - (n - 1) / 2.0f;
        float x = m == 0 ? 2 * fc / FS : sinf(2 * PI * fc / FS * m) / (PI * m);
        float w = 0.54f - 0.46f * cosf(2 * PI * i / (n - 1)); h[i] = x * w; sum += h[i]; }
    for (auto& v : h) v /= sum; return h;
}
struct Biq { float b0,b1,b2,a1,a2,z1=0,z2=0; float p(float x){float y=b0*x+z1; z1=b1*x-a1*y+z2; z2=b2*x-a2*y; return y;} };
Biq hpf300() { float w0=2*PI*300/FS, cw=cosf(w0), al=sinf(w0)/(2*0.707f), a0=1+al;
    return {(1+cw)/2/a0, -(1+cw)/a0, (1+cw)/2/a0, -2*cw/a0, (1-al)/a0}; }

// Output SNR: correlate with the known 1 kHz tone, rest = noise
double snr_db(const std::vector<float>& y, int skip) {
    double si=0, sq=0, n=0; int N = y.size() - skip;
    for (int k = skip; k < (int)y.size(); k++) { si += y[k]*cos(2*M_PI*1000*k/FS); sq += y[k]*sin(2*M_PI*1000*k/FS); }
    double a = 2*si/N, b = 2*sq/N; double sig = (a*a+b*b)/2, tot = 0;
    for (int k = skip; k < (int)y.size(); k++) { double r = y[k] - a*cos(2*M_PI*1000*k/FS) - b*sin(2*M_PI*1000*k/FS); tot += r*r; }
    n = tot / N; return 10*log10(sig/n);
}

int main() {
    std::mt19937 rng(1); std::normal_distribution<float> g(0, 1);
    auto h = lpf_taps(4500, 63);
    const int N = 12000 * 4;  // 4 s
    float offset = 1500;
    printf("CNR(dB in 9k)  envelope   sync-AM   gain   (sync AM locked offset)\n");
    for (float off : {0.0f, -2700.0f, 3500.0f}) for (float cnr = -9; cnr <= 9; cnr += 3) { offset = off;
        // noise filtered to the channel, normalised to unit power
        std::vector<cf> nz(N + 63), x(N);
        for (auto& v : nz) v = cf(g(rng), g(rng));
        double p = 0;
        std::vector<cf> nf(N);
        for (int k = 0; k < N; k++) { cf acc = 0; for (int t = 0; t < 63; t++) acc += h[t]*nz[k+t]; nf[k] = acc; p += std::norm(acc); }
        p /= N;
        float A = sqrtf(p * powf(10, cnr / 10));  // carrier amplitude for this CNR
        for (int k = 0; k < N; k++) {
            float m = 1 + 0.8f * sinf(2*PI*1000*k/FS);
            float ph = 2*PI*offset*k/FS + 0.3f;
            x[k] = A*m*cf(cosf(ph), sinf(ph)) + nf[k];
        }
        // envelope detector + 300 Hz HPF (as the stock firmware, audio up to 4.5 kHz)
        std::vector<float> ye(N), ys(N); Biq hp = hpf300();
        for (int k = 0; k < N; k++) ye[k] = hp.p(std::abs(x[k]));
        dsp::demodulate::SyncAMCore sam; sam.configure(FS); Biq hp2 = hpf300();
        for (int k = 0; k < N; k++) ys[k] = hp2.p(sam.process(x[k].real(), x[k].imag()));
        double e = snr_db(ye, FS), s = snr_db(ys, FS);
        printf("%6.0f        %7.1f   %7.1f   %+5.1f   (%.0f Hz)\n", cnr, e, s, s - e, sam.frequency_offset_hz());
    }
}
