// Delayed updates due at one time are made in the order the statements executed.
module t;
  int a = 0, b = 0;
  initial begin
    a <= #4 1;
    a <= #4 2;
    a <= #4 3;
  end
  initial #8 b <= #8 1;
  initial #12 b <= #4 2;
  initial #17 $display("a=%0d b=%0d", a, b);
endmodule
