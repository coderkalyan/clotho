// 14.11, 14.16: a cycle delay and a drive evaluate their operands when they
// execute: the count, and the index and the handle in the target. Each of these
// changes during the wait, without effect.
interface bus(input logic clk);
  logic [1:0] q = 0;
  clocking cb @(posedge clk);
    output q;
  endclocking
endinterface

module t;
  bit clk, v;
  logic [1:0] q = 0, w = 0;
  int i = 0, n = 2, m = 2;
  default clocking cb @(posedge clk);
    output q, w, v;
  endclocking
  bus a(clk);
  bus b(clk);
  virtual bus vif;
  initial repeat (8) #5 clk = !clk;
  always @(v) $display("%0d count of a drive", $time);
  initial #2 m = 3;
  initial begin
    ##m;
    $display("%0d count of a statement", $time);
  end
  initial begin
    vif = a;
    @(cb);
    cb.v <= ##n 1;
    cb.q[i] <= ##2 1;
    vif.cb.q[0] <= ##2 1;
    n = 3;
    i = 1;
    vif = b;
    #2 cb.w[i] <= 1;
    i = 0;
    #19;
    $display("index with a cycle delay: %b", q);
    $display("index between events: %b", w);
    $display("handle: a=%b b=%b", a.q, b.q);
  end
endmodule
