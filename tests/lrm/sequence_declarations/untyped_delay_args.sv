// 16.8: untyped formals may give a delay, a repetition and, as $, its upper bound.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:8] ta = 8'b10001000;
  bit [1:8] tb = 8'b01110110;

  sequence s(x, y, min, max, delay1);
    x ##delay1 y[*min:max];
  endsequence

  cover property (@(posedge clk) s(a, b, 3, $, 1)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 8; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
