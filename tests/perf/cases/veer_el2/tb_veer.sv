// Self-contained SystemVerilog testbench for the VeeR EL2 core (Cores-VeeR-EL2 tag 2.0) in its
// default AXI4 configuration (see fetch.sh), running bare-metal CoreMark.
//
// Nothing of the repository's testbench/ directory is used. This bench is written from the
// ports of design/el2_veer_wrapper.sv and supplies what a SoC around the core supplies:
//
//   * clock and reset (the reset is a real 1 -> 0 edge, released on a falling clock edge);
//   * the SRAM macros the wrapper exports through its el2_mem_if ports: the 64 KiB DCCM and ICCM
//     (four 4096 x 39 banks each) and the instruction cache (two 512 x 142 data banks, one
//     128 x 52 tag array, way-packed), built from the behavioural models of the design's own
//     design/lib/mem_lib.sv. The macro choice follows the default target's generated parameters;
//   * two AXI4 slaves over one RAM of 256 KiB at the reset vector 0x80000000, loaded with
//     $readmemh: the instruction fetch port (read channel) and the load/store port. Each accepts
//     every request at once and answers a few clocks later with the request's id. The core ties
//     its R and B ready outputs high, so the slaves never wait for them. A store to the
//     serial-I/O address 0xd0580000 (RV_SERIALIO of the generated defines) is the console and
//     the exit: the low byte is a character to print; 0xff ends the run (pass) and 0x01 ends it
//     (fail), the convention of the EL2 SoC testbenches;
//   * the ports a CoreMark run does not use, tied off: debug system bus, DMA slave, JTAG,
//     interrupts, MPC and halt/run requests, scan and BIST modes.
//
// Console characters are echoed to stdout one whole line at a time, on the falling clock edge,
// so BENCH_MARK lines (rising edge) can never split a line the check looks for.
// The core's own cycle counter times the benchmark; the run ends with the firmware's exit store.
// A cycle watchdog is the only other end.

module veer_bench_mem #(
    parameter [31:0] BASE   = 32'h8000_0000,   // RAM base = reset vector
    parameter [31:0] SERIAL = 32'hd058_0000,   // serial I/O
    parameter integer WORDS = 65536,           // 32-bit words: 256 KiB
    parameter integer ITAG  = 3,
    parameter integer LTAG  = 3
) (
    input  logic            clk,
    input  logic            rst_l,
    // instruction fetch port: read channels only
    input  logic            i_arvalid,
    output logic            i_arready,
    input  logic [ITAG-1:0] i_arid,
    input  logic [31:0]     i_araddr,
    output logic            i_rvalid,
    output logic [ITAG-1:0] i_rid,
    output logic [63:0]     i_rdata,
    output logic [1:0]      i_rresp,
    output logic            i_rlast,
    // load/store port
    input  logic            l_arvalid,
    output logic            l_arready,
    input  logic [LTAG-1:0] l_arid,
    input  logic [31:0]     l_araddr,
    output logic            l_rvalid,
    output logic [LTAG-1:0] l_rid,
    output logic [63:0]     l_rdata,
    output logic [1:0]      l_rresp,
    output logic            l_rlast,
    input  logic            l_awvalid,
    output logic            l_awready,
    input  logic [LTAG-1:0] l_awid,
    input  logic [31:0]     l_awaddr,
    input  logic            l_wvalid,
    output logic            l_wready,
    input  logic [63:0]     l_wdata,
    input  logic [7:0]      l_wstrb,
    output logic            l_bvalid,
    output logic [LTAG-1:0] l_bid,
    output logic [1:0]      l_bresp,
    // a byte stored to the serial-I/O address, for one clock
    output logic            ser_valid,
    output logic [7:0]      ser_byte
);

  logic [31:0] mem [0:WORDS-1];

  integer w;
  initial begin
    for (w = 0; w < WORDS; w = w + 1) mem[w] = 32'h0;
    $readmemh("coremark.hex", mem);
  end

  function automatic logic in_ram(input logic [31:0] a);
    in_ram = (a >= BASE) && (a < BASE + WORDS * 4);
  endfunction

  // The aligned 8-byte word holding byte address a, zero outside the RAM (the response then
  // says DECERR); the master picks its byte lanes.
  function automatic logic [63:0] rd64(input logic [31:0] a);
    logic [31:0] wi;
    wi = (a - BASE) >> 2;
    wi[0] = 1'b0;
    if (in_ram(a)) rd64 = {mem[wi+1], mem[wi]};
    else rd64 = 64'h0;
  endfunction

  // OKAY inside the RAM, DECERR elsewhere.
  function automatic logic [1:0] resp(input logic [31:0] a);
    resp = in_ram(a) ? 2'b00 : 2'b11;
  endfunction

  // Read requests are accepted every clock; the response follows two clocks after the request.
  assign i_arready = 1'b1;
  assign l_arready = 1'b1;

  // A write needs both its address and its data beat; each is accepted once and held until the
  // pair is complete, then committed on the next clock.
  logic            aw_have = 1'b0, w_have = 1'b0;
  logic [31:0]     aw_addr;
  logic [LTAG-1:0] aw_id;
  logic [63:0]     w_data;
  logic [7:0]      w_strb;
  assign l_awready = !aw_have;
  assign l_wready  = !w_have;

  // response pipelines (stage 0)
  logic            i_v0, l_v0, b_v0;
  logic [ITAG-1:0] i_id0;
  logic [LTAG-1:0] l_id0, b_id0;
  logic [63:0]     i_d0, l_d0;
  logic [1:0]      i_r0, l_r0;

  logic [31:0] tmp;
  integer      lane;
  integer      widx;

  always @(posedge clk) begin
    ser_valid <= 1'b0;
    if (!rst_l) begin
      aw_have <= 1'b0;
      w_have <= 1'b0;
      i_v0 <= 1'b0; i_rvalid <= 1'b0;
      l_v0 <= 1'b0; l_rvalid <= 1'b0;
      b_v0 <= 1'b0; l_bvalid <= 1'b0;
      i_rlast <= 1'b1;
      l_rlast <= 1'b1;
      l_bresp <= 2'b00;
    end else begin
      // reads
      i_v0 <= i_arvalid;
      i_id0 <= i_arid;
      i_d0 <= rd64(i_araddr);
      i_r0 <= resp(i_araddr);
      i_rvalid <= i_v0; i_rid <= i_id0; i_rdata <= i_d0; i_rresp <= i_r0;

      l_v0 <= l_arvalid;
      l_id0 <= l_arid;
      l_d0 <= rd64(l_araddr);
      l_r0 <= resp(l_araddr);
      l_rvalid <= l_v0; l_rid <= l_id0; l_rdata <= l_d0; l_rresp <= l_r0;

      // writes: accept
      if (l_awvalid && l_awready) begin
        aw_have <= 1'b1;
        aw_addr <= l_awaddr;
        aw_id <= l_awid;
      end
      if (l_wvalid && l_wready) begin
        w_have <= 1'b1;
        w_data <= l_wdata;
        w_strb <= l_wstrb;
      end
      // writes: commit, then respond
      b_v0 <= 1'b0;
      l_bvalid <= b_v0; l_bid <= b_id0;
      if (aw_have && w_have) begin
        aw_have <= 1'b0;
        w_have <= 1'b0;
        b_v0 <= 1'b1;
        b_id0 <= aw_id;
        if (aw_addr == SERIAL) begin
          ser_valid <= 1'b1;
          ser_byte <= w_data[7:0];
        end else if (in_ram(aw_addr)) begin
          for (lane = 0; lane < 8; lane = lane + 1) begin
            if (w_strb[lane]) begin
              widx = ((aw_addr - BASE) >> 3) * 2 + (lane >> 2);
              tmp = mem[widx];
              tmp[8*(lane%4) +: 8] = w_data[8*lane +: 8];
              mem[widx] = tmp;
            end
          end
        end
      end
    end
  end

endmodule


module tb_veer;
  import el2_pkg::*;
`include "el2_param.vh"
  ;

  localparam integer MAX_CYCLES = 6000000;   // watchdog; the firmware ends the run long before

  // ------------------------------------------------------------------
  // Clock and reset

  reg clk = 1'b0;
  always #5 clk = ~clk;

  reg rst_l = 1'b1;
  initial begin
    #3 rst_l = 1'b0;
    repeat (4) @(negedge clk);
    rst_l = 1'b1;
  end

`ifdef BENCH_MARKS
  bench_marker bench_marker_i (.clk(clk));
`endif

  // ------------------------------------------------------------------
  // The core. Ports are connected by name (.*) to the nets below: tied inputs first, then the
  // two AXI ports the bench serves, then the outputs it does not read.

  wire        dbg_rst_l = rst_l;
  wire [31:1] rst_vec   = 31'(`RV_RESET_VEC >> 1);
  wire [31:1] nmi_vec   = 31'(`RV_NMI_VEC >> 1);
  wire [31:1] jtag_id   = {4'h1, 16'h0, 11'h045};
  wire        nmi_int   = 1'b0;

  wire        lsu_bus_clk_en = 1'b1;
  wire        ifu_bus_clk_en = 1'b1;
  wire        dbg_bus_clk_en = 1'b1;
  wire        dma_bus_clk_en = 1'b1;

  wire                          timer_int     = 1'b0;
  wire                          soft_int      = 1'b0;
  wire [pt.PIC_TOTAL_INT:1]     extintsrc_req = '0;

  wire        jtag_tck    = 1'b0;
  wire        jtag_tms    = 1'b0;
  wire        jtag_tdi    = 1'b0;
  wire        jtag_trst_n = rst_l;
  wire [31:4] core_id     = '0;

  wire        mpc_debug_halt_req = 1'b0;
  wire        mpc_debug_run_req  = 1'b0;
  wire        mpc_reset_run_req  = 1'b1;   // run after reset
  wire        i_cpu_halt_req     = 1'b0;
  wire        i_cpu_run_req      = 1'b0;
  wire        scan_mode          = 1'b0;
  wire        mbist_mode         = 1'b0;

  wire        dmi_core_enable   = 1'b1;
  wire        dmi_uncore_enable = 1'b0;
  wire [31:0] dmi_uncore_rdata  = '0;

  // debug system bus master: nothing answers (the core never issues a request)
  wire                       sb_axi_awready = 1'b0;
  wire                       sb_axi_wready  = 1'b0;
  wire                       sb_axi_bvalid  = 1'b0;
  wire [1:0]                 sb_axi_bresp   = '0;
  wire [pt.SB_BUS_TAG-1:0]   sb_axi_bid     = '0;
  wire                       sb_axi_arready = 1'b0;
  wire                       sb_axi_rvalid  = 1'b0;
  wire [pt.SB_BUS_TAG-1:0]   sb_axi_rid     = '0;
  wire [63:0]                sb_axi_rdata   = '0;
  wire [1:0]                 sb_axi_rresp   = '0;
  wire                       sb_axi_rlast   = 1'b0;

  // DMA slave: no master
  wire                       dma_axi_awvalid = 1'b0;
  wire [pt.DMA_BUS_TAG-1:0]  dma_axi_awid    = '0;
  wire [31:0]                dma_axi_awaddr  = '0;
  wire [2:0]                 dma_axi_awsize  = '0;
  wire [2:0]                 dma_axi_awprot  = '0;
  wire [7:0]                 dma_axi_awlen   = '0;
  wire [1:0]                 dma_axi_awburst = '0;
  wire                       dma_axi_wvalid  = 1'b0;
  wire [63:0]                dma_axi_wdata   = '0;
  wire [7:0]                 dma_axi_wstrb   = '0;
  wire                       dma_axi_wlast   = 1'b0;
  wire                       dma_axi_bready  = 1'b0;
  wire                       dma_axi_arvalid = 1'b0;
  wire [pt.DMA_BUS_TAG-1:0]  dma_axi_arid    = '0;
  wire [31:0]                dma_axi_araddr  = '0;
  wire [2:0]                 dma_axi_arsize  = '0;
  wire [2:0]                 dma_axi_arprot  = '0;
  wire [7:0]                 dma_axi_arlen   = '0;
  wire [1:0]                 dma_axi_arburst = '0;
  wire                       dma_axi_rready  = 1'b0;

  // instruction fetch port: read channels only; the write channels' ready/valid inputs are
  // tied (the core never writes through it)
  wire                       ifu_axi_awready = 1'b1;
  wire                       ifu_axi_wready  = 1'b1;
  wire                       ifu_axi_bvalid  = 1'b0;
  wire [1:0]                 ifu_axi_bresp   = '0;
  wire [pt.IFU_BUS_TAG-1:0]  ifu_axi_bid     = '0;
  wire                       ifu_axi_arvalid;
  wire                       ifu_axi_arready;
  wire [pt.IFU_BUS_TAG-1:0]  ifu_axi_arid;
  wire [31:0]                ifu_axi_araddr;
  wire                       ifu_axi_rvalid;
  wire [pt.IFU_BUS_TAG-1:0]  ifu_axi_rid;
  wire [63:0]                ifu_axi_rdata;
  wire [1:0]                 ifu_axi_rresp;
  wire                       ifu_axi_rlast;

  // load/store port
  wire                       lsu_axi_awvalid;
  wire                       lsu_axi_awready;
  wire [pt.LSU_BUS_TAG-1:0]  lsu_axi_awid;
  wire [31:0]                lsu_axi_awaddr;
  wire                       lsu_axi_wvalid;
  wire                       lsu_axi_wready;
  wire [63:0]                lsu_axi_wdata;
  wire [7:0]                 lsu_axi_wstrb;
  wire                       lsu_axi_bvalid;
  wire [1:0]                 lsu_axi_bresp;
  wire [pt.LSU_BUS_TAG-1:0]  lsu_axi_bid;
  wire                       lsu_axi_arvalid;
  wire                       lsu_axi_arready;
  wire [pt.LSU_BUS_TAG-1:0]  lsu_axi_arid;
  wire [31:0]                lsu_axi_araddr;
  wire                       lsu_axi_rvalid;
  wire [pt.LSU_BUS_TAG-1:0]  lsu_axi_rid;
  wire [63:0]                lsu_axi_rdata;
  wire [1:0]                 lsu_axi_rresp;
  wire                       lsu_axi_rlast;

  // outputs the bench does not read: trace port, unused AXI channels, debug system bus, DMA
  // slave responses, ECC and performance-counter flags, JTAG and halt/run status, DMI
  wire [31:0]                trace_rv_i_insn_ip;
  wire [31:0]                trace_rv_i_address_ip;
  wire                       trace_rv_i_valid_ip;
  wire                       trace_rv_i_exception_ip;
  wire [4:0]                 trace_rv_i_ecause_ip;
  wire                       trace_rv_i_interrupt_ip;
  wire [31:0]                trace_rv_i_tval_ip;

  wire [3:0]                 lsu_axi_awregion;
  wire [7:0]                 lsu_axi_awlen;
  wire [2:0]                 lsu_axi_awsize;
  wire [1:0]                 lsu_axi_awburst;
  wire                       lsu_axi_awlock;
  wire [3:0]                 lsu_axi_awcache;
  wire [2:0]                 lsu_axi_awprot;
  wire [3:0]                 lsu_axi_awqos;
  wire                       lsu_axi_wlast;
  wire                       lsu_axi_bready;
  wire [3:0]                 lsu_axi_arregion;
  wire [7:0]                 lsu_axi_arlen;
  wire [2:0]                 lsu_axi_arsize;
  wire [1:0]                 lsu_axi_arburst;
  wire                       lsu_axi_arlock;
  wire [3:0]                 lsu_axi_arcache;
  wire [2:0]                 lsu_axi_arprot;
  wire [3:0]                 lsu_axi_arqos;
  wire                       lsu_axi_rready;

  wire                       ifu_axi_awvalid;
  wire [pt.IFU_BUS_TAG-1:0]  ifu_axi_awid;
  wire [31:0]                ifu_axi_awaddr;
  wire [3:0]                 ifu_axi_awregion;
  wire [7:0]                 ifu_axi_awlen;
  wire [2:0]                 ifu_axi_awsize;
  wire [1:0]                 ifu_axi_awburst;
  wire                       ifu_axi_awlock;
  wire [3:0]                 ifu_axi_awcache;
  wire [2:0]                 ifu_axi_awprot;
  wire [3:0]                 ifu_axi_awqos;
  wire                       ifu_axi_wvalid;
  wire [63:0]                ifu_axi_wdata;
  wire [7:0]                 ifu_axi_wstrb;
  wire                       ifu_axi_wlast;
  wire                       ifu_axi_bready;
  wire [3:0]                 ifu_axi_arregion;
  wire [7:0]                 ifu_axi_arlen;
  wire [2:0]                 ifu_axi_arsize;
  wire [1:0]                 ifu_axi_arburst;
  wire                       ifu_axi_arlock;
  wire [3:0]                 ifu_axi_arcache;
  wire [2:0]                 ifu_axi_arprot;
  wire [3:0]                 ifu_axi_arqos;
  wire                       ifu_axi_rready;

  wire                       sb_axi_awvalid;
  wire [pt.SB_BUS_TAG-1:0]   sb_axi_awid;
  wire [31:0]                sb_axi_awaddr;
  wire [3:0]                 sb_axi_awregion;
  wire [7:0]                 sb_axi_awlen;
  wire [2:0]                 sb_axi_awsize;
  wire [1:0]                 sb_axi_awburst;
  wire                       sb_axi_awlock;
  wire [3:0]                 sb_axi_awcache;
  wire [2:0]                 sb_axi_awprot;
  wire [3:0]                 sb_axi_awqos;
  wire                       sb_axi_wvalid;
  wire [63:0]                sb_axi_wdata;
  wire [7:0]                 sb_axi_wstrb;
  wire                       sb_axi_wlast;
  wire                       sb_axi_bready;
  wire                       sb_axi_arvalid;
  wire [pt.SB_BUS_TAG-1:0]   sb_axi_arid;
  wire [31:0]                sb_axi_araddr;
  wire [3:0]                 sb_axi_arregion;
  wire [7:0]                 sb_axi_arlen;
  wire [2:0]                 sb_axi_arsize;
  wire [1:0]                 sb_axi_arburst;
  wire                       sb_axi_arlock;
  wire [3:0]                 sb_axi_arcache;
  wire [2:0]                 sb_axi_arprot;
  wire [3:0]                 sb_axi_arqos;
  wire                       sb_axi_rready;

  wire                       dma_axi_awready;
  wire                       dma_axi_wready;
  wire                       dma_axi_bvalid;
  wire [1:0]                 dma_axi_bresp;
  wire [pt.DMA_BUS_TAG-1:0]  dma_axi_bid;
  wire                       dma_axi_arready;
  wire                       dma_axi_rvalid;
  wire [pt.DMA_BUS_TAG-1:0]  dma_axi_rid;
  wire [63:0]                dma_axi_rdata;
  wire [1:0]                 dma_axi_rresp;
  wire                       dma_axi_rlast;

  wire                       iccm_ecc_single_error;
  wire                       iccm_ecc_double_error;
  wire                       dccm_ecc_single_error;
  wire                       dccm_ecc_double_error;
  wire                       dec_tlu_perfcnt0;
  wire                       dec_tlu_perfcnt1;
  wire                       dec_tlu_perfcnt2;
  wire                       dec_tlu_perfcnt3;
  wire                       jtag_tdo;
  wire                       jtag_tdoEn;
  wire                       mpc_debug_halt_ack;
  wire                       mpc_debug_run_ack;
  wire                       debug_brkpt_status;
  wire                       o_cpu_halt_ack;
  wire                       o_cpu_halt_status;
  wire                       o_debug_mode_status;
  wire                       o_cpu_run_ack;
  wire                       dmi_uncore_en;
  wire                       dmi_uncore_wr_en;
  wire [6:0]                 dmi_uncore_addr;
  wire [31:0]                dmi_uncore_wdata;
  wire                       dmi_active;

  // The two memory interface ports of the wrapper are two modports of one interface.
  el2_mem_if mem_if ();

  el2_veer_wrapper dut (
      .el2_mem_export   (mem_if.veer_sram_src),
      .el2_icache_export(mem_if.veer_icache_src),
      .*
  );

  // ------------------------------------------------------------------
  // AXI slaves, RAM and serial I/O

  wire       ser_valid;
  wire [7:0] ser_byte;

  veer_bench_mem #(
      .BASE(`RV_RESET_VEC),
      .SERIAL(`RV_SERIALIO),
      .ITAG(pt.IFU_BUS_TAG),
      .LTAG(pt.LSU_BUS_TAG)
  ) ram (
      .clk(clk), .rst_l(rst_l),
      .i_arvalid(ifu_axi_arvalid), .i_arready(ifu_axi_arready),
      .i_arid(ifu_axi_arid), .i_araddr(ifu_axi_araddr),
      .i_rvalid(ifu_axi_rvalid), .i_rid(ifu_axi_rid), .i_rdata(ifu_axi_rdata),
      .i_rresp(ifu_axi_rresp), .i_rlast(ifu_axi_rlast),
      .l_arvalid(lsu_axi_arvalid), .l_arready(lsu_axi_arready),
      .l_arid(lsu_axi_arid), .l_araddr(lsu_axi_araddr),
      .l_rvalid(lsu_axi_rvalid), .l_rid(lsu_axi_rid), .l_rdata(lsu_axi_rdata),
      .l_rresp(lsu_axi_rresp), .l_rlast(lsu_axi_rlast),
      .l_awvalid(lsu_axi_awvalid), .l_awready(lsu_axi_awready),
      .l_awid(lsu_axi_awid), .l_awaddr(lsu_axi_awaddr),
      .l_wvalid(lsu_axi_wvalid), .l_wready(lsu_axi_wready),
      .l_wdata(lsu_axi_wdata), .l_wstrb(lsu_axi_wstrb),
      .l_bvalid(lsu_axi_bvalid), .l_bid(lsu_axi_bid), .l_bresp(lsu_axi_bresp),
      .ser_valid(ser_valid), .ser_byte(ser_byte)
  );

  // ------------------------------------------------------------------
  // SRAM macros behind the wrapper's el2_mem_if ports (default target: DCCM and ICCM 64 KiB
  // in four banks of 4096 x (32 data + 7 ECC); I-cache 2 ways x 2 banks, way-packed, with ECC).
  // The core drives the macro clock; every macro has the same test/BIST pins, tied off.

  // DCCM
  logic [pt.DCCM_NUM_BANKS-1:0][38:0] dccm_q;
  for (genvar i = 0; i < pt.DCCM_NUM_BANKS; i++) begin : dccm_loop
    ram_4096x39 bank (
        .CLK(mem_if.clk),
        .ME(mem_if.dccm_clken[i]),
        .WE(mem_if.dccm_wren_bank[i]),
        .ADR(mem_if.dccm_addr_bank[i]),
        .D({mem_if.dccm_wr_ecc_bank[i], mem_if.dccm_wr_data_bank[i]}),
        .Q(dccm_q[i]),
        .ROP(),
        .TEST1(1'b0), .RME(1'b0), .RM(4'b0000), .LS(1'b0), .DS(1'b0), .SD(1'b0),
        .TEST_RNM(1'b0), .BC1(1'b0), .BC2(1'b0)
    );
    assign mem_if.dccm_bank_dout[i] = dccm_q[i][31:0];
    assign mem_if.dccm_bank_ecc[i]  = dccm_q[i][38:32];
  end

  // ICCM (the firmware runs from the AXI RAM; the ICCM is present but idle)
  logic [pt.ICCM_NUM_BANKS-1:0][38:0] iccm_q;
  for (genvar i = 0; i < pt.ICCM_NUM_BANKS; i++) begin : iccm_loop
    ram_4096x39 bank (
        .CLK(mem_if.clk),
        .ME(mem_if.iccm_clken[i]),
        .WE(mem_if.iccm_wren_bank[i]),
        .ADR(mem_if.iccm_addr_bank[i]),
        .D({mem_if.iccm_bank_wr_ecc[i], mem_if.iccm_bank_wr_data[i]}),
        .Q(iccm_q[i]),
        .ROP(),
        .TEST1(1'b0), .RME(1'b0), .RM(4'b0000), .LS(1'b0), .DS(1'b0), .SD(1'b0),
        .TEST_RNM(1'b0), .BC1(1'b0), .BC2(1'b0)
    );
    assign mem_if.iccm_bank_dout[i] = iccm_q[i][31:0];
    assign mem_if.iccm_bank_ecc[i]  = iccm_q[i][38:32];
  end

  // I-cache data: per bank one macro holding both ways (2 x 71 bits), with per-bit write enables
  for (genvar k = 0; k < pt.ICACHE_BANKS_WAY; k++) begin : icdata_loop
    ram_be_512x142 bank (
        .CLK(mem_if.clk),
        .ME(|mem_if.ic_bank_way_clken_final[k]),
        .WE(|mem_if.ic_b_sb_wren[k]),
        .WEM(mem_if.ic_b_sb_bit_en_vec[k]),
        .ADR(mem_if.ic_rw_addr_bank_q[k]),
        .D({pt.ICACHE_NUM_WAYS{mem_if.ic_sb_wr_data[k][70:0]}}),
        .Q(mem_if.wb_packeddout_pre[k]),
        .ROP(),
        .TEST1(1'b0), .RME(1'b0), .RM(4'b0000), .LS(1'b0), .DS(1'b0), .SD(1'b0),
        .TEST_RNM(1'b0), .BC1(1'b0), .BC2(1'b0)
    );
  end

  // I-cache tags: one macro holding both ways (2 x 26 bits)
  ram_be_128x52 ictag (
      .CLK(mem_if.clk),
      .ME(|mem_if.ic_tag_clken_final),
      .WE(|mem_if.ic_tag_wren_q[pt.ICACHE_NUM_WAYS-1:0]),
      .WEM(mem_if.ic_tag_wren_biten_vec[51:0]),
      .ADR(mem_if.ic_rw_addr_q),
      .D({pt.ICACHE_NUM_WAYS{mem_if.ic_tag_wr_data[25:0]}}),
      .Q(mem_if.ic_tag_data_raw_packed_pre[51:0]),
      .ROP(),
      .TEST1(1'b0), .RME(1'b0), .RM(4'b0000), .LS(1'b0), .DS(1'b0), .SD(1'b0),
      .TEST_RNM(1'b0), .BC1(1'b0), .BC2(1'b0)
  );

  // The unpacked-way read paths of the interface are not used with way-packed arrays.
  assign mem_if.wb_dout_pre_up       = '0;
  assign mem_if.ic_tag_data_raw_pre  = '0;

  // ------------------------------------------------------------------
  // Console: a byte stored to the serial-I/O address. Lines are echoed whole.

  localparam integer LINE_MAX = 256;
  reg [7:0] line [0:LINE_MAX-1];
  integer len = 0;
  integer ci;

  always @(negedge clk) begin
    if (ser_valid) begin
      if (ser_byte == 8'hff || ser_byte == 8'h01) begin
        for (ci = 0; ci < len; ci = ci + 1) $write("%c", line[ci]);
        if (len != 0) $write("\n");
        $write("*** EXIT %0d ***\n", ser_byte == 8'hff ? 0 : 1);
        $finish;
      end else if (ser_byte == 8'h0a) begin
        for (ci = 0; ci < len; ci = ci + 1) $write("%c", line[ci]);
        $write("\n");
        len = 0;
      end else if (len < LINE_MAX) begin
        line[len] = ser_byte;
        len = len + 1;
      end
    end
  end

  integer cycles = 0;
  always @(posedge clk) begin
    cycles = cycles + 1;
    if (cycles == MAX_CYCLES) begin
      $write("VEER TIMEOUT after %0d cycles\n", cycles);
      $finish;
    end
  end

endmodule
