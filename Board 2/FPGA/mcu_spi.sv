// mcu_spi.sv
// SPI slave for the MCU, using the iCE40 hard SPI block (SB_SPI).
// Mode 0, MSB first. Byte 0 returns the status; command 0x01 <ctrl> sets armed.

module mcu_spi (
    input  logic       clk,          // 24 MHz
    input  logic       reset,        // active high
    input  logic       sck,
    input  logic       cs_n,
    input  logic       mosi,
    output logic       miso,
    input  logic [7:0] status,       // sampled when CS goes low
    output logic       clear_flags,  // 1-clock pulse when status is sampled
    output logic       armed         // control register bit 0
);

    localparam logic [7:0] CMD_WRITE_CTRL = 8'h01;

    // SB_SPI registers (right SPI block)
    localparam logic [7:0] SPICR1  = 8'h29;
    localparam logic [7:0] SPICR2  = 8'h2A;
    localparam logic [7:0] SPISR   = 8'h2C;
    localparam logic [7:0] SPITXDR = 8'h2D;
    localparam logic [7:0] SPIRXDR = 8'h2E;

    localparam int TRDY = 3;   // SPISR bits
    localparam int RRDY = 2;

    logic       sb_stb, sb_rw, sb_ack;
    logic [7:0] sb_adr, sb_wdata, sb_rdata;

    SB_SPI #(.BUS_ADDR74("0b0010")) spi_hard (
        .SBCLKI(clk),
        .SBRWI(sb_rw),
        .SBSTBI(sb_stb),
        .SBADRI7(sb_adr[7]), .SBADRI6(sb_adr[6]), .SBADRI5(sb_adr[5]), .SBADRI4(sb_adr[4]),
        .SBADRI3(sb_adr[3]), .SBADRI2(sb_adr[2]), .SBADRI1(sb_adr[1]), .SBADRI0(sb_adr[0]),
        .SBDATI7(sb_wdata[7]), .SBDATI6(sb_wdata[6]), .SBDATI5(sb_wdata[5]), .SBDATI4(sb_wdata[4]),
        .SBDATI3(sb_wdata[3]), .SBDATI2(sb_wdata[2]), .SBDATI1(sb_wdata[1]), .SBDATI0(sb_wdata[0]),
        .SBDATO7(sb_rdata[7]), .SBDATO6(sb_rdata[6]), .SBDATO5(sb_rdata[5]), .SBDATO4(sb_rdata[4]),
        .SBDATO3(sb_rdata[3]), .SBDATO2(sb_rdata[2]), .SBDATO1(sb_rdata[1]), .SBDATO0(sb_rdata[0]),
        .SBACKO(sb_ack),
        .SPIIRQ(), .SPIWKUP(),
        .MI(1'b0), .SI(mosi), .SCKI(sck), .SCSNI(cs_n),
        .SO(miso), .SOE(),
        .MO(), .MOE(), .SCKO(), .SCKOE(),
        .MCSNO3(), .MCSNO2(), .MCSNO1(), .MCSNO0(),
        .MCSNOE3(), .MCSNOE2(), .MCSNOE1(), .MCSNOE0()
    );

    // CS edge detection
    logic [2:0] cs_s;
    always_ff @(posedge clk) cs_s <= {cs_s[1:0], cs_n};

    logic cs_fall, cs_rise, selected;
    assign cs_fall  =  cs_s[2] && !cs_s[1];
    assign cs_rise  = !cs_s[2] &&  cs_s[1];
    assign selected = !cs_s[1];

    typedef enum logic [2:0] {
        S_INIT_CR2, S_INIT_CR1, S_IDLE, S_REENABLE, S_CHECK, S_GOT_BYTE
    } state_t;

    state_t     state, next;
    logic [7:0] rdata, command;
    logic       fall_pending, rise_pending, first_byte, zero_pending;

    always_ff @(posedge clk) begin
        clear_flags <= 0;

        if (reset) begin
            state        <= S_INIT_CR2;
            sb_stb       <= 0;
            sb_rw        <= 0;
            sb_adr       <= 0;
            sb_wdata     <= 0;
            fall_pending <= 0;
            rise_pending <= 0;
            first_byte   <= 1;
            zero_pending <= 0;
            command      <= 0;
            armed        <= 1;
        end else begin
            if (cs_fall) fall_pending <= 1;
            if (cs_rise) rise_pending <= 1;

            if (sb_stb) begin
                // Wait for the bus access to finish
                if (sb_ack) begin
                    sb_stb <= 0;
                    rdata  <= sb_rdata;
                    state  <= next;
                end
            end else begin
                case (state)
                S_INIT_CR2: begin   // slave, mode 0, MSB first
                    sb_adr <= SPICR2; sb_wdata <= 8'h00; sb_rw <= 1; sb_stb <= 1;
                    next   <= S_INIT_CR1;
                end

                S_INIT_CR1: begin   // enable
                    sb_adr <= SPICR1; sb_wdata <= 8'h80; sb_rw <= 1; sb_stb <= 1;
                    next   <= S_IDLE;
                end

                S_IDLE: begin
                    if (rise_pending) begin
                        // CS high: disable to flush, then enable again
                        rise_pending <= cs_rise;
                        zero_pending <= 0;
                        sb_adr <= SPICR1; sb_wdata <= 8'h00; sb_rw <= 1; sb_stb <= 1;
                        next   <= S_REENABLE;
                    end else if (fall_pending) begin
                        // CS low: send the status first
                        fall_pending <= cs_fall;
                        clear_flags  <= 1;
                        first_byte   <= 1;
                        zero_pending <= 1;
                        sb_adr <= SPITXDR; sb_wdata <= status; sb_rw <= 1; sb_stb <= 1;
                        next   <= S_IDLE;
                    end else if (selected) begin
                        sb_adr <= SPISR; sb_rw <= 0; sb_stb <= 1;
                        next   <= S_CHECK;
                    end
                end

                S_REENABLE: begin
                    sb_adr <= SPICR1; sb_wdata <= 8'h80; sb_rw <= 1; sb_stb <= 1;
                    next   <= S_IDLE;
                end

                S_CHECK: begin
                    if (rdata[RRDY]) begin
                        sb_adr <= SPIRXDR; sb_rw <= 0; sb_stb <= 1;
                        next   <= S_GOT_BYTE;
                    end else if (rdata[TRDY] && zero_pending) begin
                        // Status sent: send 0 for byte 1
                        zero_pending <= 0;
                        sb_adr <= SPITXDR; sb_wdata <= 8'h00; sb_rw <= 1; sb_stb <= 1;
                        next   <= S_IDLE;
                    end else begin
                        state <= S_IDLE;
                    end
                end

                S_GOT_BYTE: begin
                    if (first_byte) begin
                        command    <= rdata;
                        first_byte <= 0;
                    end else if (command == CMD_WRITE_CTRL) begin
                        armed <= rdata[0];
                    end
                    state <= S_IDLE;
                end

                default: state <= S_INIT_CR2;
                endcase
            end
        end
    end

endmodule
