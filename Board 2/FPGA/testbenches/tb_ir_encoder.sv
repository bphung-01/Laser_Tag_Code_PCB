// tb_ir_encoder.sv

`timescale 1ns/1ps

module tb_ir_encoder;

    logic clk = 0;
    always #20.833 clk = ~clk;   // 24 MHz

    logic reset = 1;
    logic send = 0;
    logic player_two = 0;
    logic ir_tx, busy;

    ir_encoder dut (.clk(clk), .reset(reset), .send(send),
                    .player_two(player_two), .ir_tx(ir_tx), .busy(busy));

    initial begin
        #1000 reset = 0;

        // P1 shot
        player_two = 0;
        send = 1; #100; send = 0;
        #25_000_000;

        // P2 shot
        player_two = 1;
        send = 1; #100; send = 0;
        #25_000_000;

        $finish;
    end

endmodule
