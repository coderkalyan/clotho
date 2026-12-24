// 11.4.2: on a real operand ++ and -- step by 1.0 and keep the fraction.
module top;
  real r, y;
  initial begin
    r = 1.5;
    y = r++;
    $display("y=%4.2f r=%4.2f", y, r);
    y = --r;
    $display("y=%4.2f r=%4.2f", y, r);
  end
endmodule
