// 16.8: a named sequence may be declared in an interface.
interface ifc(input logic clk);
  bit a, b;
  sequence s;
    @(posedge clk) a ##1 b;
  endsequence
endinterface

module top;
  bit clk;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;

  ifc i(clk);

  cover property (i.s) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      i.a = ta[n];
      i.b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
