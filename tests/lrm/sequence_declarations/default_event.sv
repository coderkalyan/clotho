// 16.8: a default actual argument may be an event expression.
module top;
  bit clk;
  bit a;
  int n;

  sequence s(x, event ev = posedge clk);
    @(ev) x;
  endsequence

  cover property (s(a)) $display("match at time %0d", $time);

  initial
    for (n = 1; n <= 3; n++) begin
      a = (n != 2);
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
