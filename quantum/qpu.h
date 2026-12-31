#ifndef OHL_QPU_H
#define OHL_QPU_H

#include "component.h"
#include <stdint.h>

/* Minimal 2-qubit state-vector quantum processor (QPU), dependency-free.
 * Bus map (20 in / 17 out, XPU-compatible):
 *   in[0..15]  = data word (encoded gate for load_w)
 *   in[16]     = load_w  (apply encoded gate)
 *   in[17]     = load_a  (reset state to |00>)
 *   in[18]     = exec    (measure/collapse seeded, drive result)
 *   in[19]     = read    (drive last measured state)
 *   out[0..15] = measured basis state 0..3, out[16] = done
 * Encoded gate word: bits[3:0]=gate (0=H,1=X,2=Z,3=RZ,4=CNOT,5=RESET),
 * bits[4]=q1/control, bits[5]=q2/target, bits[11:8]=RZ angle index (2π/16).
 * Complex amplitudes use Q14 fixed point; probability readout is Q16. */
#define QPU_QUBITS 2
#define QPU_STATES 4
#define QPU_SCALE  16384
#define QPU_G_H     0
#define QPU_G_X     1
#define QPU_G_Z     2
#define QPU_G_RZ    3
#define QPU_G_CNOT  4
#define QPU_G_RESET 5
#define QPU_WORD(g, q1, q2, angle) \
    ((uint16_t)((g) | ((q1) << 4) | ((q2) << 5) | ((angle) << 8)))

Component *qpu_create(const char *name);
void qpu_reset(Component *qpu);
void qpu_set_seed(Component *qpu, uint32_t seed);
void qpu_set_noise(Component *qpu, int permille);
void qpu_gate_h(Component *qpu, int qubit);
void qpu_gate_x(Component *qpu, int qubit);
void qpu_gate_z(Component *qpu, int qubit);
void qpu_gate_rz(Component *qpu, int qubit, int angle_index);
void qpu_gate_cnot(Component *qpu, int control, int target);
void qpu_apply_encoded(Component *qpu, uint16_t word);
void qpu_load_w(Component *qpu, uint16_t word);
void qpu_load_a(Component *qpu, uint16_t word);
void qpu_exec(Component *qpu);
void qpu_read(Component *qpu, int addr);
int  qpu_done(const Component *qpu);
int  qpu_measured(const Component *qpu);
int  qpu_cycles(const Component *qpu);
int  qpu_measure(Component *qpu); /* sample + collapse, returns basis state */
int  qpu_probability_q16(const Component *qpu, int state);
int  qpu_bloch_z_q14(const Component *qpu, int qubit);
int  qpu_amplitude(const Component *qpu, int state, int imag); /* Q14 */
int  qpu_bell(Component *qpu);
int  qpu_deutsch_jozsa(Component *qpu, int balanced); /* returns measured data bit */
int  qpu_grover2(Component *qpu, int marked_state);    /* returns measured state */

#endif
