// A synchronous drive goes to the instance the handle represented when the
// statement was executed.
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
  virtual bus v;

  initial #10 clk = 1;

  initial begin
    v = b;
    #3 v.cb.q <= 1;
    v = a;
    #8 $display("%0d %0d", a.q, b.q);
  end
endmodule
