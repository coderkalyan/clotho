// 28.16, 28.4: the first of two delays is the rise delay, the second the fall delay.
module top;
  logic a = 0, b = 1;
  wire y;
  and #(7, 3) g(y, a, b);
  always @(y) if ($time >= 100) $display("%0d y=%b", $time, y);
  initial begin
    #100 a = 1;
    #20 a = 0;
    #20 $finish;
  end
endmodule
