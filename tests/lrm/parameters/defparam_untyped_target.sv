// 23.10: a target with no type and no range takes the type and range of the defparam value.
module m;
  parameter U = 8'hA5;
  localparam int BITS = $bits(U);
  parameter B = 3'h2;
  task show();
    real r;
    $display("integral %0d %0d", BITS, U);
    r = B;
    $display("real %f", r);
  endtask
endmodule
module top;
  m u();
  defparam u.U = 4'sh9;
  defparam u.B = 9.6;
  initial u.show();
endmodule
