// 16.8: an untyped formal argument may stand for an event expression.
module top;
  bit clk;
  bit a;
  int n;

  sequence s(ev, x);
    @(ev) x;
  endsequence

  cover property (s(posedge clk, a)) $display("match at time %0d", $time);

  initial
    for (n = 1; n <= 3; n++) begin
      a = (n != 2);
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
