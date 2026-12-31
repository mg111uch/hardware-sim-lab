// npu4_pe.sv — one signed INT4 MAC processing element of the OHL NPU4.
// Computes one 4-term dot product: c = sum_{k=0..3} A[i][k] * W[j][k].
// A and W are 16-bit words with 4 signed INT4 nibbles (element k in bits 4*k).
module npu4_pe #(
    parameter int K = 4
)(
    input  logic [15:0] a_word,
    input  logic [15:0] w_word,
    output logic signed [15:0] c
);
    function automatic logic signed [15:0] sext4(input logic [3:0] v);
        sext4 = {{12{v[3]}}, v}; // sign-extend signed INT4 -> 16-bit
    endfunction

    always_comb begin
        logic signed [15:0] acc;
        acc = 16'sd0;
        for (int k = 0; k < K; k = k + 1)
            acc = acc + (sext4(a_word[4*k +: 4]) *
                         sext4(w_word[4*k +: 4]));
        c = acc;
    end
endmodule
