// 16.8: a named sequence may be declared in a package.
package p;
  bit g;
  sequence s(x);
    x ##1 g;
  endsequence
endpackage

module top;
  bit clk;
  bit a;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tg = 6'b011001;

  cover property (@(posedge clk) p::s(a)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      p::g = tg[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
