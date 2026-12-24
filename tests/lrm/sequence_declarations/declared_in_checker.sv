// 16.8: a named sequence may be declared in a checker.
checker chk(logic x, y, event ck);
  sequence s;
    x ##1 y;
  endsequence

  cover property (@ck s) $display("match at time %0d", $time);
endchecker

module top;
  bit clk;
  logic a, b;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;

  chk c(a, b, posedge clk);

  initial
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
