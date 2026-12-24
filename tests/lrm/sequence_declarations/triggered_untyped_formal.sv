// 16.9.11: triggered may be applied to an untyped formal argument.
module top;
  bit clk;
  bit r, a, b, c;
  int n;
  bit [1:6] tr = 6'b100100;
  bit [1:6] ta = 6'b100010;
  bit [1:6] tb = 6'b010000;
  bit [1:6] tc = 6'b001001;

  sequence t;
    a ##1 b;
  endsequence

  sequence s(x, y);
    @(posedge clk) x.triggered ##1 y;
  endsequence

  cover property (@(posedge clk) r ##1 s(t, c)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      r = tr[n];
      a = ta[n];
      b = tb[n];
      c = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
