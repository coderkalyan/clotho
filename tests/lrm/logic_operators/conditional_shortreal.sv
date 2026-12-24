// 11.4.11: an integral arm is cast to shortreal if the other arm is shortreal and
// to real if it is real. 2**25 + 1 is exact only as a real.
module t;
  logic one = 1'b1;
  int i = 33554433;
  shortreal sr = 1.0;
  real r = 1.0;
  real result;
  initial begin
    result = one ? i : sr;
    $display("int and shortreal: %0.1f", result);
    result = one ? i : r;
    $display("int and real: %0.1f", result);
  end
endmodule
