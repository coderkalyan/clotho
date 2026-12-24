// Synchronous drives through handles take effect at the next clocking event,
// each in its own instance.
interface bus (input logic clk);
  int q = 0;
  clocking cb @(posedge clk);
    output q;
  endclocking
endinterface

module top;
  logic clk = 0;
  bus a(clk);
  bus b(clk);
  virtual bus v, w;

  initial #10 clk = 1;

  initial begin
    v = a;
    w = b;
    #3;
    v.cb.q <= 4;
    w.cb.q <= 5;
    #6 $display("at 9: %0d %0d", a.q, b.q);
    #2 $display("at 11: %0d %0d", a.q, b.q);
  end
endmodule
