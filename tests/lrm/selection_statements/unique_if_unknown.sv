// 12.4.2 with 12.4: an x condition is not true, so it does not overlap with
// the true one and there is no violation.
module top;
  logic a = 1'bx, b = 1;

  initial begin
    unique if (a) $display("a");
    else if (b)   $display("b");
  end
endmodule
