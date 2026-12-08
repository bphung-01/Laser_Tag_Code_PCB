// tb_ir_test_top.sv

`timescale 1ns/1ps

// Simulation model of the internal oscillator (24 MHz)
module HSOSC #(parameter CLKHF_DIV = 2'b00) (
    input  logic CLKHFPU, CLKHFEN,
    output logic CLKHF
);
    initial CLKHF = 0;
    always #20.833 CLKHF = ~CLKHF;
endmodule

module tb_ir_test_top;

    logic fire_n = 1, reset_n = 0;
    logic ir_rx_n = 1;
    logic ir_tx, hit_int, fire_int;

    ir_test_top dut (.fire_n(fire_n), .reset_n(reset_n), .ir_rx_n(ir_rx_n),
                     .ir_tx(ir_tx), .hit_int(hit_int), .fire_int(fire_int));

    initial begin
        #1000 reset_n = 1;

        // Press and release fire: fire_int should go high once
        fire_n = 0; #30_000_000;
        fire_n = 1; #30_000_000;

        // Opponent (P1) shot arrives: hit_int should pulse once
        ir_rx_n = 0; #1_800_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #600_000;   ir_rx_n = 1; #600_000;
        ir_rx_n = 0; #1_200_000; ir_rx_n = 1; #5_000_000;

        $finish;
    end

    always @(posedge fire_int) $display("fire_int at %0t", $time);
    always @(posedge hit_int)  $display("hit_int at %0t", $time);

endmodule
