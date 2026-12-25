// 20.5: $rtoi truncates the real value towards zero; it does not round.
module top;
  real r;
  initial begin
    r = 123.99;
    $display("123.99 %0d", $rtoi(r));
    r = -1.9;
    $display("-1.9 %0d", $rtoi(r));
    r = 0.5;
    $display("0.5 %0d", $rtoi(r));
    r = 2147483647.9;
    $display("largest %0d", $rtoi(r));
    r = -2147483648.9;
    $display("smallest %0d", $rtoi(r));
  end
endmodule
