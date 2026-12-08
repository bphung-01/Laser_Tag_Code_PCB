// tb_ir_decoder.sv

`timescale 1ns/1ps

module tb_ir_decoder;

    logic clk = 0;
    always #20.833 clk = ~clk;   // 24 MHz

    logic reset = 1;
    logic ir_rx_n = 1;
    logic hit_p1, hit_p2;
    logic [3:0] shooter_id;

    ir_decoder dut (.clk(clk), .reset(reset), .ir_rx_n(ir_rx_n),
                    .hit_p1(hit_p1), .hit_p2(hit_p2), .shooter_id(shooter_id));

    initial begin
        #1000 reset = 0;

        // P1 packet: header, 1010_0101
        ir_rx_n = 0; #1_800_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #5_000_000;

        // P2 packet: header, 1100_0011
        ir_rx_n = 0; #1_800_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #5_000_000;

        $finish;
    end

    always @(posedge clk) begin
        if (hit_p1) $display("hit_p1, shooter_id = %b", shooter_id);
        if (hit_p2) $display("hit_p2, shooter_id = %b", shooter_id);
    end

endmodule
