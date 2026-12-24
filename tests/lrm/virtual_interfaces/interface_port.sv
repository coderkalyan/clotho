// A port of the interface is reached through a handle as what it connects to.
interface bus (input logic clk);
  int x = 0;
endinterface

module top;
  logic c1 = 0, c2 = 0;
  bus a(c1);
  bus b(c2);
  virtual bus v;

  initial #5 c1 = 1;
  initial #10 c2 = 1;

  initial begin
    v = b;
    @(posedge v.clk);
    $display("%b at %0d", v.clk, $time);
  end
endmodule
