// 11.4.1, Table 11-1: the arithmetic assignment operators apply to a real variable.
module top;
  real r;
  initial begin
    r = 7.0;
    r /= 2;
    $display("%4.2f", r);
    r *= 2;
    $display("%4.2f", r);
    r -= 0.25;
    $display("%4.2f", r);
    r += 1;
    $display("%4.2f", r);
  end
endmodule
