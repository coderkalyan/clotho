// 16.8.1: cast compatible is enough, so an int actual may be passed to an enum formal.
module top;
  typedef enum {RED, GREEN, BLUE} color_t;
  bit clk;
  int k;
  int n;

  sequence s(color_t x);
    x == GREEN;
  endsequence

  cover property (@(posedge clk) s(k)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 3; n++) begin
      k = n - 1;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
