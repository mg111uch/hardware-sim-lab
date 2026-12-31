// npu4.sv — top-level synthesizable INT4 4x4 matrix engine matching OHL npu4.c.
// Ports mirror CPU16's NPU bus:
//   data_in[15:0] = packed 4 INT4 nibbles (or row index when read=1)
//   load_w / load_a / exec / read = one-cycle strobes
//   data_out[15:0] = packed 4 INT4 result row; done = high after exec
module npu4 (
    input  logic        clk,
    input  logic        rst_n,
    input  logic [15:0] data_in,
    input  logic        load_w,
    input  logic        load_a,
    input  logic        exec,
    input  logic        read,
    output logic [15:0] data_out,
    output logic        done
);
    logic [15:0] w_col  [0:3]; // transposed: w_col[j] packs B[k][j] over k
    logic [15:0] a_mem  [0:3];
    logic [15:0] c_mem [0:3];
    logic [1:0]  w_ptr, a_ptr;
    logic [1:0]  row_idx;
    logic        running;
    logic        done_r;

    // 4 PEs = 2x2 compute tile reused across the 4 output rows.
    logic signed [15:0] pe_c [0:3];
    genvar g;
    generate
        for (g = 0; g < 4; g = g + 1) begin : gen_pe
            npu4_pe u_pe (
                .a_word(a_mem[row_idx]),
                .w_word(w_col[g]),
                .c(pe_c[g])
            );
        end
    endgenerate

    function automatic logic [3:0] sat4(input logic signed [15:0] v);
        if (v > 16'sd7) sat4 = 4'h7;
        else if (v < -16'sd8) sat4 = 4'h8;
        else sat4 = v[3:0];
    endfunction

    wire [15:0] packed_row = {sat4(pe_c[3]), sat4(pe_c[2]),
                              sat4(pe_c[1]), sat4(pe_c[0])};

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            w_ptr <= 2'd0; a_ptr <= 2'd0; row_idx <= 2'd0;
            running <= 1'b0; done_r <= 1'b0;
            data_out <= 16'd0;
            for (int i = 0; i < 4; i++) begin
                w_col[i] <= 16'd0; a_mem[i] <= 16'd0; c_mem[i] <= 16'd0;
            end
        end else begin
            if (load_w) begin
                // Transpose B row w_ptr into column words: w_col[j][4*w_ptr] = B[w_ptr][j]
                for (int j = 0; j < 4; j++)
                    w_col[j][4*w_ptr +: 4] <= data_in[4*j +: 4];
                w_ptr <= w_ptr + 2'd1;
                done_r <= 1'b0;
            end else if (load_a) begin
                a_mem[a_ptr] <= data_in;
                a_ptr <= a_ptr + 2'd1;
                done_r <= 1'b0;
            end else if (exec) begin
                row_idx <= 2'd0;
                running <= 1'b1;
                done_r <= 1'b0;
            end else if (running) begin
                c_mem[row_idx] <= packed_row;
                if (row_idx == 2'd3) begin
                    running <= 1'b0;
                    done_r  <= 1'b1;
                end
                row_idx <= row_idx + 2'd1;
            end else if (read) begin
                data_out <= c_mem[data_in[1:0]];
            end
        end
    end

    assign done = done_r;
endmodule
