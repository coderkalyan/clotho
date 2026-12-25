// A.6.5, note 36: a comma-separated event expression is one actual argument in parentheses.
module top;
  bit clk;
  bit a;
  int n;

  sequence s(event ev, x);
    @(ev) x;
  endsequence

  cover property (s((posedge clk, negedge clk), a)) $display("match at time %0d", $time);

  initial
    for (n = 1; n <= 2; n++) begin
      a = (n == 1);
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
