// min and max compare unsigned elements as unsigned (7.12.1, 11.4.4).
module top;
  bit [7:0] q[$] = '{8'd3, 8'd200, 8'd7};
  bit [7:0] r[$];
  initial begin
    r = q.min();
    $display("min %0d", r[0]);
    r = q.max();
    $display("max %0d", r[0]);
  end
endmodule
