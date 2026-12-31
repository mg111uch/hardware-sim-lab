// tb_npu4.sv — SystemVerilog testbench replaying the canonical OHL 4x4 INT4
// matmul golden vectors from benchmarks/matmul4x4.h.
`timescale 1ns/1ps
module tb_npu4;
    logic        clk = 1'b0;
    logic        rst_n = 1'b0;
    logic [15:0] data_in = 16'd0;
    logic        load_w = 1'b0, load_a = 1'b0, exec = 1'b0, read = 1'b0;
    logic [15:0] data_out;
    logic        done;
    int          cyc = 0;

    npu4 dut (.*);

    always #5 clk = ~clk;

    localparam logic [15:0] A [0:3] = '{16'h0101, 16'h1010, 16'h0011, 16'h1100};
    localparam logic [15:0] B [0:3] = '{16'h1001, 16'h0110, 16'h0101, 16'h1010};
    localparam logic [15:0] C [0:3] = '{16'h1102, 16'h1120, 16'h1111, 16'h1111};

    task automatic tick();
        @(posedge clk); #1; cyc++;
    endtask

    initial begin
        repeat (2) @(posedge clk);
        rst_n = 1'b1;
        for (int i = 0; i < 4; i++) begin
            data_in = B[i]; load_w = 1'b1; tick();
            load_w = 1'b0;
            data_in = A[i]; load_a = 1'b1; tick();
            load_a = 1'b0;
        end
        exec = 1'b1; tick(); exec = 1'b0;
        for (int i = 0; i < 4; i++) tick(); // 4 PE rows
        if (!done) $fatal(1, "NPU4 done never asserted");
        for (int r = 0; r < 4; r++) begin
            data_in = r; read = 1'b1; tick(); read = 1'b0;
            #1;
            if (data_out !== C[r])
                $fatal(1, "NPU4 row %0d = %04h, expected %04h", r, data_out, C[r]);
        end
        $display("NPU4 SV testbench PASS: 4x4 INT4 matmul, %0d clock cycles", cyc);
        $finish;
    end
endmodule
