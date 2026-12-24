// 16.8: an actual expression is one operand of the expression it is substituted into.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:4] ta = 4'b1101;
  bit [1:4] tb = 4'b1010;

  // !(a && b), not !a && b.
  sequence s(x);
    !x;
  endsequence

  cover property (@(posedge clk) s(a && b)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
