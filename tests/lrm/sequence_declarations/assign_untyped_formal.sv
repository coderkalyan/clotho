// 16.8: an untyped formal bound to a local variable is replaced by it, even as an lvalue.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:6] ta = 6'b100100;
  bit [1:6] tb = 6'b010000;

  sequence s(x);
    (a, x = n) ##1 b;
  endsequence

  property p;
    int v;
    @(posedge clk) s(v) ##1 v == 1;
  endproperty

  cover property (p) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
