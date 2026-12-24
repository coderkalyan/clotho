// 16.6, 16.8.1: a formal argument is current in a clocking event and sampled elsewhere.
module top;
  bit clk;
  bit a;
  int n;

  sequence s(reg sig);
    @(posedge sig) !sig && a;
  endsequence

  cover property (s(clk)) $display("match at time %0d", $time);

  initial
    for (n = 1; n <= 3; n++) begin
      a = (n != 2);
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
