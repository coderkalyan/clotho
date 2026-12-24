// 16.8: the actual of an untyped formal argument has its self-determined width.
module top;
  bit clk;
  bit [3:0] p, q;
  int n;

  // The 4-bit sum 15 + 1 wraps to 0 although it is compared with a 32-bit literal.
  sequence s(x);
    x == 0;
  endsequence

  cover property (@(posedge clk) s(p + q)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 3; n++) begin
      p = (n == 1) ? 15 : (n == 2) ? 1 : 0;
      q = (n == 3) ? 0 : 1;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
