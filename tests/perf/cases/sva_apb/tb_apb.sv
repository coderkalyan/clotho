// Pure-SystemVerilog APB master + self-checking testbench for apb_slave, with the bus-protocol
// checker (apb_checker.sv) attached by `bind`. The stimulus is the directed list followed by an LCG
// stream, both defined in ref.py, which also predicts every number printed here and by the checker.
// The master drives at the falling clock edge, so what the checker samples at the rising edge is
// stable. With -DINJECT (case sva_apb_fail) the master corrupts one transfer: it flips bit 0 of
// pwdata after the first wait-state tick of the first SCRATCH write, which breaks `$stable(pwdata)`
// exactly once.
bind apb_slave apb_checker chk (.*);

module tb_apb;
  localparam int unsigned N_LCG = 400000;

  logic clk = 1'b0;
  always #5 clk = ~clk;

`ifdef BENCH_MARKS
  bench_marker bench_marker_i (.clk(clk));  // unit: rising clock edges
`endif

  logic        presetn = 1'b0;
  logic        psel = 1'b0, penable = 1'b0, pwrite = 1'b0;
  logic [7:0]  paddr = 8'd0;
  logic [31:0] pwdata = 32'd0;
  wire         pready, pslverr;
  wire  [31:0] prdata;

  apb_slave dut (.pclk(clk), .presetn(presetn), .psel(psel), .penable(penable), .pwrite(pwrite),
                 .paddr(paddr), .pwdata(pwdata), .pready(pready), .pslverr(pslverr), .prdata(prdata));

  // The testbench's own model of the register block and its tallies.
  logic [31:0] m_ctrl = 32'd0, m_data = 32'd0, m_scratch = 32'd0, rdsum = 32'd0;
  int unsigned m_nwr = 0, xfer_idx = 0;
  int unsigned c_xfers = 0, c_wr = 0, c_rd = 0, c_err = 0, c_mism = 0;

  task automatic xfer(input bit wr, input logic [7:0] a, input logic [31:0] d, input bit corrupt);
    logic [31:0] cur = d, rd, exp;
    bit flipped = 1'b0, err, exp_err;
    logic [5:0] idx = a[7:2];
    @(negedge clk);  // setup tick
    psel = 1'b1; penable = 1'b0; pwrite = wr; paddr = a; pwdata = d;
    @(negedge clk);  // access ticks
    penable = 1'b1;
    forever begin
      @(posedge clk);
      if (pready) break;
      @(negedge clk);
      if (corrupt && !flipped) begin
        pwdata = pwdata ^ 32'd1;
        cur = pwdata;
        flipped = 1'b1;
      end
    end
    rd = prdata;
    err = pslverr;
    exp_err = (idx > 6'd3) || (wr && idx == 6'd2);
    if (err !== exp_err) c_mism++;
    if (exp_err) c_err++;
    if (wr) begin
      if (!exp_err) begin
        case (idx)
          6'd0: m_ctrl = cur;
          6'd1: m_data = cur;
          default: m_scratch = cur;
        endcase
        m_nwr++;
        c_wr++;
      end
    end else begin
      case (idx)
        6'd0: exp = m_ctrl;
        6'd1: exp = m_data;
        6'd2: exp = m_nwr;
        6'd3: exp = m_scratch;
        default: exp = 32'd0;
      endcase
      if (rd !== exp) c_mism++;
      if (!exp_err) c_rd++;
      rdsum += rd ^ (xfer_idx * 32'h85EBCA6B);
    end
    c_xfers++;
    xfer_idx++;
  endtask

  // g idle ticks (psel low); none for g == 0, so the next transfer follows back to back.
  task automatic idle(input int unsigned g);
    if (g > 0) begin
      @(negedge clk);
      psel = 1'b0;
      penable = 1'b0;
      repeat (g - 1) @(negedge clk);
    end
  endtask

  logic [31:0] s;
  logic [2:0] top;
  logic [5:0] idx;

  initial begin
    repeat (4) @(negedge clk);
    presetn = 1'b1;  // changes at a falling edge, so no sampled tick sees it move
    // directed
    xfer(1, 8'h00, 32'hA5A5A5A5, 0); idle(0);
    xfer(0, 8'h00, 32'd0, 0);        idle(0);
    xfer(1, 8'h04, 32'h0000BEEF, 0); idle(1);
    xfer(0, 8'h04, 32'd0, 0);        idle(0);
`ifdef INJECT
    xfer(1, 8'h0C, 32'hC0FFEE00, 1); idle(2);
`else
    xfer(1, 8'h0C, 32'hC0FFEE00, 0); idle(2);
`endif
    xfer(0, 8'h0C, 32'd0, 0);        idle(0);
    xfer(0, 8'h08, 32'd0, 0);        idle(0);
    xfer(1, 8'h08, 32'h1, 0);        idle(1);
    xfer(0, 8'h10, 32'd0, 0);        idle(0);
    xfer(1, 8'hFC, 32'h12345678, 0); idle(3);
    xfer(0, 8'h08, 32'd0, 0);        idle(0);
    // LCG stream
    s = 32'h00C0FFEE;
    for (int unsigned i = 0; i < N_LCG; i++) begin
      s = s * 32'd1664525 + 32'd1013904223;
      top = s[31:29];
      idx = (top == 3'd7) ? 6'(4 + ((s >> 16) % 60)) : 6'(s[28:27]);
      xfer(s[26], {idx, 2'b00}, s ^ (s >> 13), 0);
      idle(s[23:22]);
    end
    // end: four idle ticks after the last transfer's own gap
    @(negedge clk);
    psel = 1'b0;
    penable = 1'b0;
    repeat (4) @(negedge clk);
    $display("APB_TB_DONE xfers=%0d wr=%0d rd=%0d err=%0d rdsum=%0d mism=%0d", c_xfers, c_wr, c_rd, c_err, rdsum,
             c_mism);
    $finish;
  end

  initial begin
    #100000000;
    $display("APB_TB_TIMEOUT");
    $finish;
  end
endmodule
