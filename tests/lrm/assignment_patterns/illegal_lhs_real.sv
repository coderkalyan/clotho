// 10.9, 6.24.3: a member on the left shall have a bit-stream type, which real is not.
module top;
  real v [2] = '{1.0, 2.0};
  real a, b;
  initial begin
    '{a, b} = v;
    $display("%0d %0d", a == 1.0, b == 2.0);
  end
endmodule
