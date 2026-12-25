// 16.8, 16.9.2.1: an instance may have an empty match, as its body may.
module top;
  bit clk;
  bit a, b;
  int n;

  sequence s;
    a[*0:1];
  endsequence

  // a stays 0, so only the empty match of s is left: b alone.
  cover property (@(posedge clk) s ##1 b) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 3; n++) begin
      b = (n == 2);
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
