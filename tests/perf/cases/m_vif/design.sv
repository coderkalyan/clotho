// m_vif: virtual-interface drive (tier 1 micro).
//
// A class `driver` holds a `virtual bus_if` handle and, every clock edge, drives three
// signals (nonblocking, through the handle) and reads one (`ack`, driven by the monitor).
// A module `bus_mon` samples the signals through the interface port, folds them into a
// checksum and drives `ack`. Unit of work: one clock cycle. Expected final line: ref.py.

interface bus_if (
    input logic clk
);
  logic [31:0] addr = 32'd0;
  logic [31:0] data = 32'd0;
  logic        valid = 1'b0;
  logic        ack = 1'b0;
endinterface

class driver;
  virtual bus_if vif;
  bit [31:0] s;
  int unsigned acks;

  function new(virtual bus_if v, bit [31:0] seed);
    vif = v;
    s = seed;
    acks = 0;
  endfunction

  task run();
    forever begin
      @(posedge vif.clk);
      acks += vif.ack;
      s ^= s << 13;
      s ^= s >> 17;
      s ^= s << 5;
      vif.addr  <= s;
      vif.data  <= s * 32'h01000193 ^ 32'hDEADBEEF;
      vif.valid <= (s[2:0] != 3'd0);
    end
  endtask
endclass

module bus_mon #(
    parameter int CYCLES = 1
) (
    bus_if bus,
    output bit [31:0] acc,
    output int nvalid,
    output bit done
);
  int edges;

  initial begin
    acc = 32'd1;
    nvalid = 0;
    done = 1'b0;
    edges = 0;
  end

  always @(posedge bus.clk) begin
    bus.ack <= bus.valid;
    if (bus.valid) begin
      acc = acc * 33 + (bus.addr ^ bus.data);
      nvalid = nvalid + 1;
    end
    edges = edges + 1;
    if (edges == CYCLES) done = 1'b1;
  end
endmodule

module top;
  localparam int CYCLES = 20000000;
  localparam bit [31:0] SEED = 32'h2545F491;

  reg clk = 1'b0;
  always #5 clk = ~clk;

`ifdef BENCH_MARKS
  bench_marker bench_marker_i (.clk(clk));
`endif

  bus_if bus (.clk(clk));
  bit [31:0] acc;
  int nvalid;
  bit done;
  bus_mon #(.CYCLES(CYCLES)) mon (.bus(bus), .acc(acc), .nvalid(nvalid), .done(done));

  driver d;
  initial begin
    d = new(bus, SEED);
    d.run();
  end

  initial begin
    wait (done);
    #1;  // the driver's work for the last edge is complete
    $display("m_vif nvalid=%0d acc=%08x acks=%0d", nvalid, acc, d.acks);
    $finish;
  end
endmodule
