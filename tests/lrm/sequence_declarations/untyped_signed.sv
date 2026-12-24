// 16.8: the actual of an untyped formal argument keeps its signedness.
module top;
  bit clk;
  bit signed [3:0] p, q;
  int n;

  sequence s(x);
    x < 0;
  endsequence

  cover property (@(posedge clk) s(p - q)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 3; n++) begin
      p = (n == 2) ? 2 : 0;
      q = (n == 3) ? 3 : 1;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
