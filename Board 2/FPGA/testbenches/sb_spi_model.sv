// sb_spi_model.sv
// Simulation-only stand-in for the iCE40 SB_SPI hard block: slave mode 0,
// MSB first, and only the registers mcu_spi uses. Leave this file out if
// your simulator already has Lattice's SB_SPI model.

module SB_SPI #(parameter BUS_ADDR74 = "0b0000") (
    input  logic SBCLKI, SBRWI, SBSTBI,
    input  logic SBADRI7, SBADRI6, SBADRI5, SBADRI4, SBADRI3, SBADRI2, SBADRI1, SBADRI0,
    input  logic SBDATI7, SBDATI6, SBDATI5, SBDATI4, SBDATI3, SBDATI2, SBDATI1, SBDATI0,
    input  logic MI, SI, SCKI, SCSNI,
    output logic SBDATO7, SBDATO6, SBDATO5, SBDATO4, SBDATO3, SBDATO2, SBDATO1, SBDATO0,
    output logic SBACKO, SPIIRQ, SPIWKUP,
    output logic SO, SOE, MO, MOE, SCKO, SCKOE,
    output logic MCSNO3, MCSNO2, MCSNO1, MCSNO0,
    output logic MCSNOE3, MCSNOE2, MCSNOE1, MCSNOE0
);

    logic [7:0] adr, wdata;
    logic [7:0] rdata = 0;
    logic       ack = 0;
    assign SBACKO = ack;
    assign adr   = {SBADRI7, SBADRI6, SBADRI5, SBADRI4, SBADRI3, SBADRI2, SBADRI1, SBADRI0};
    assign wdata = {SBDATI7, SBDATI6, SBDATI5, SBDATI4, SBDATI3, SBDATI2, SBDATI1, SBDATI0};
    assign {SBDATO7, SBDATO6, SBDATO5, SBDATO4, SBDATO3, SBDATO2, SBDATO1, SBDATO0} = rdata;

    logic       en = 0, tx_full = 0, rrdy = 0, loaded = 0;
    logic [7:0] txdr = 0, rxdr = 0, tx_shift = 0, rx_shift = 0;
    logic [2:0] count = 0;
    logic [2:0] sck_s = 0, cs_s = 3'b111;

    always_ff @(posedge SBCLKI) begin
        sck_s <= {sck_s[1:0], SCKI};
        cs_s  <= {cs_s[1:0],  SCSNI};
    end

    logic sck_rise, sck_fall, cs_fall, selected;
    assign sck_rise = !sck_s[2] &&  sck_s[1];
    assign sck_fall =  sck_s[2] && !sck_s[1];
    assign cs_fall  =  cs_s[2]  && !cs_s[1];
    assign selected = !cs_s[1];

    assign SO  = tx_shift[7];
    assign SOE = selected;
    assign {SPIIRQ, SPIWKUP, MO, MOE, SCKO, SCKOE} = 0;
    assign {MCSNO3, MCSNO2, MCSNO1, MCSNO0} = 4'hF;
    assign {MCSNOE3, MCSNOE2, MCSNOE1, MCSNOE0} = 0;

    always_ff @(posedge SBCLKI) begin
        // System bus: one-clock ACK per access
        ack <= 0;
        if (SBSTBI && !ack) begin
            ack <= 1;
            if (SBRWI) begin
                case (adr[3:0])
                    4'h9: en <= wdata[7];                       // SPICR1
                    4'hD: begin txdr <= wdata; tx_full <= 1; end // SPITXDR
                    default: ;
                endcase
            end else begin
                case (adr[3:0])
                    4'hC: rdata <= {4'b0, !tx_full, rrdy, 2'b0}; // SPISR
                    4'hE: begin rdata <= rxdr; rrdy <= 0; end    // SPIRXDR
                    default: rdata <= 0;
                endcase
            end
        end

        // SPI slave
        if (!en) begin
            count    <= 0;
            loaded   <= 0;
            tx_full  <= 0;
            rrdy     <= 0;
            tx_shift <= 0;
        end else if (cs_fall) begin
            count  <= 0;
            loaded <= 0;
        end else if (selected) begin
            if (count == 0 && !loaded && tx_full) begin
                tx_shift <= txdr;
                tx_full  <= 0;
                loaded   <= 1;
            end
            if (sck_rise) begin
                rx_shift <= {rx_shift[6:0], SI};
                count    <= count + 1;
                if (count == 7) begin
                    rxdr <= {rx_shift[6:0], SI};
                    rrdy <= 1;
                end
            end
            if (sck_fall) begin
                tx_shift <= {tx_shift[6:0], 1'b0};
                if (count == 0) loaded <= 0;   // byte done: load the next one
            end
        end
    end

endmodule
