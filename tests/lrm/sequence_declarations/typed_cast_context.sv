// F.4.1, 6.24.1: an actual is cast to its formal's type as if assigned to a variable of it.
module top;
  bit clk;
  bit [3:0] p, q;
  int n;

  // The sum is evaluated in 8 bits, so 15 + 1 is 16.
  sequence s(byte x);
    x == 16;
  endsequence

  cover property (@(posedge clk) s(p + q)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 3; n++) begin
      p = (n == 2) ? 15 : 14;
      q = 1;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
