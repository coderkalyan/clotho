// Reading a clocking block input through a handle gives the value sampled in
// the represented instance, not the current value of the signal.
interface bus (input logic clk);
  int d = 0;
  clocking cb @(posedge clk);
    input d;
  endclocking
endinterface

module top;
  logic clk = 0;
  bus a(clk);
  bus b(clk);
  virtual bus v;

  initial #10 clk = 1;

  initial begin
    a.d = 1;
    b.d = 2;
    #12;
    a.d = 3;
    b.d = 4;
    v = a;
    $display("a %0d %0d", v.cb.d, v.d);
    v = b;
    $display("b %0d %0d", v.cb.d, v.d);
  end
endmodule
