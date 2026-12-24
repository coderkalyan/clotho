// 9.4.2 and Table 9-2: a change that is undone in the same time step is still a
// change. By ruling (9.4.2) this holds as well for the result of an operator.
// How often a repeated wait without an edge runs is left open (4.7), so those
// waits here are made once.
interface bus_if;
  logic clk = 0;
endinterface

class Item;
  int x;
endclass

module top;
  bus_if bus();
  virtual bus_if vi;
  Item o = new;
  Item p = new;
  logic a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, s = 0;
  logic [3:0] v = 4'b0000;
  int m = 0, n = 0;
  event ev;
  int rises = 0, falls = 0, bit_rises = 0, bit_falls = 0;

  initial @(v[3:2]) $display("part-select at %0d", $time);
  initial @(a or b) $display("list of signals at %0d", $time);
  initial @(o.x or c) $display("property beside a signal at %0d", $time);
  initial @(p.x or e) $display("signal beside a property at %0d", $time);
  initial @(posedge f or ev) $display("signal beside a named event at %0d", $time);

  initial begin
    vi = bus;
    @(posedge vi.clk or d) $display("signal beside a virtual interface at %0d", $time);
  end

  initial @(m + n) $display("operator at %0d", $time);

  always @(posedge s) rises++;
  always @(negedge s) falls++;
  always @(posedge v[0]) bit_rises++;
  always @(negedge v[0]) bit_falls++;

  initial begin
    #1 v[1] = 1;  // not selected
    v[1] = 0;
    #1 v[2] = 1;
    v[2] = 0;
    #1 a = 1;
    a = 0;
    #1 o.x = 1;
    o.x = 0;
    #1 e = 1;
    e = 0;
    #1 f = 1;
    f = 0;
    #1 d = 1;
    d = 0;
    #1 m = 1;
    m = 0;
    #1 s = 1;
    s = 0;
    #1 v[0] = 1;
    v[0] = 0;
    #1 $display("signal: posedge %0d, negedge %0d", rises, falls);
    $display("bit-select: posedge %0d, negedge %0d", bit_rises, bit_falls);
  end
endmodule
