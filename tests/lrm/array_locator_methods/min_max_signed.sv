// min and max compare signed elements as signed (7.12.1, 11.4.4).
module top;
  byte q[$] = '{3, -5, 7};
  byte r[$];
  initial begin
    r = q.min();
    $display("min %0d", r[0]);
    r = q.max();
    $display("max %0d", r[0]);
  end
endmodule
