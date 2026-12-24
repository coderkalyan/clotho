// 16.8.1, F.4.1: an actual passed through two typed formals is cast to each type in turn.
module top;
  bit clk;
  bit [7:0] v;
  int n;

  sequence inner(int y);
    y == -1;
  endsequence

  // 8'hFF becomes the byte -1, then the int -1. Cast straight to int it is 255.
  sequence outer(byte x);
    inner(x);
  endsequence

  cover property (@(posedge clk) outer(v)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 3; n++) begin
      v = (n == 2) ? 8'hFF : 8'h01;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
