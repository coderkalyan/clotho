// 9.2.2.2.1: the list holds the variables, not the expressions they are in, so
// a change that leaves the result of the expression the same still triggers.
module top;
  logic a = 0, b = 0, y;

  always_comb begin
    y = a & b;
    if ($time > 0) $display("run at %0d", $time);
  end

  initial #1 a = 1;
endmodule
