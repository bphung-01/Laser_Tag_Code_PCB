// tb_mcu_spi.sv
// Acts as the MCU: reads the status and writes the control register.
// Compile with mcu_spi.sv and sb_spi_model.sv.

`timescale 1ns/1ps

module tb_mcu_spi;

    logic clk = 0;
    always #20.833 clk = ~clk;   // 24 MHz

    logic       reset = 1;
    logic       sck = 0, cs_n = 1, mosi = 0;
    logic       miso, clear_flags, armed;
    logic [7:0] status = 0;

    mcu_spi dut (.clk(clk), .reset(reset), .sck(sck), .cs_n(cs_n), .mosi(mosi),
                 .miso(miso), .status(status), .clear_flags(clear_flags),
                 .armed(armed));

    int clears = 0;
    int errors = 0;
    always @(posedge clk) if (clear_flags) clears++;

    // One byte, mode 0, 1.25 MHz (400 ns per half clock)
    task automatic spiByte(input logic [7:0] out, output logic [7:0] in);
        for (int i = 7; i >= 0; i--) begin
            mosi = out[i];
            #400 sck = 1;
            in[i] = miso;
            #400 sck = 0;
        end
    endtask

    task automatic check(input string what, input logic [7:0] got, input logic [7:0] want);
        if (got === want) $display("PASS  %s = %h", what, got);
        else begin
            $display("FAIL  %s = %h, expected %h", what, got, want);
            errors++;
        end
    endtask

    logic [7:0] rx;

    initial begin
        #1000 reset = 0;
        #2000;

        // Read status: 1 byte
        status = 8'h2A;
        cs_n = 0; #1000;
        spiByte(8'h00, rx);
        cs_n = 1; #2000;
        check("status read", rx, 8'h2A);
        check("clear_flags pulses", clears, 1);

        // Disarm: 0x01 0x00
        status = 8'h15;
        cs_n = 0; #1000;
        spiByte(8'h01, rx);
        check("status during write", rx, 8'h15);
        spiByte(8'h00, rx);
        check("second byte", rx, 8'h00);
        cs_n = 1; #2000;
        check("armed after 0x01 0x00", armed, 0);

        // Arm again: 0x01 0x01
        cs_n = 0; #1000;
        spiByte(8'h01, rx);
        spiByte(8'h01, rx);
        cs_n = 1; #2000;
        check("armed after 0x01 0x01", armed, 1);

        // A read (0x00 with an extra byte) must not change armed
        status = 8'hC3;
        cs_n = 0; #1000;
        spiByte(8'h00, rx);
        check("status read again", rx, 8'hC3);
        spiByte(8'h00, rx);
        cs_n = 1; #2000;
        check("armed unchanged", armed, 1);
        check("clear_flags pulses", clears, 4);

        if (errors == 0) $display("All tests passed");
        else             $display("%0d test(s) failed", errors);
        $finish;
    end

endmodule
