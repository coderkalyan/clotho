// 20.8.2, Table 20-4: $floor and $ceil round down and up, also below zero,
// and return real, so the result is not limited to the range of int.
module top;
  real x;
  initial begin
    x = 1.5;
    $display("floor 1.5 %0.3f", $floor(x));
    $display("ceil 1.5 %0.3f", $ceil(x));
    x = -1.5;
    $display("floor -1.5 %0.3f", $floor(x));
    $display("ceil -1.5 %0.3f", $ceil(x));
    x = 7.9;
    $display("real quotient %0.3f", $floor(x) / 2);
    x = 1.0e10 + 0.5;
    $display("floor beyond int %0.3f", $floor(x));
  end
endmodule
