// 16.8.1: the event expression passed to an event formal argument may have an iff.
module top;
  bit clk, en;
  bit a = 1;
  int n;

  sequence s(event ev);
    @(ev) a;
  endsequence

  cover property (s(posedge clk iff en)) $display("match at time %0d", $time);

  initial
    for (n = 1; n <= 3; n++) begin
      en = (n != 2);
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
