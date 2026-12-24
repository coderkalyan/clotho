// min and max order by the with expression and return the element (7.12.1).
module top;
  int q[$] = '{25, 19, 31, 48};
  int r[$];
  initial begin
    r = q.min(x) with (x % 10);
    $display("min %0d", r[0]);
    r = q.max(x) with (x % 10);
    $display("max %0d", r[0]);
  end
endmodule
