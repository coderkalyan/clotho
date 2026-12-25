// The sign of the expression, not of the element, governs the comparison (7.12.1, 11.4.4).
module top;
  byte q[$] = '{3, -1, 2};
  byte r[$];
  initial begin
    r = q.max(x) with (unsigned'(x));
    $display("max %0d", r[0]);
  end
endmodule
