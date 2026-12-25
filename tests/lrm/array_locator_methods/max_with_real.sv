// A real with expression over integral elements is compared as real (7.12.1, 11.4.4).
module top;
  int q[$] = '{5, 7, 6};
  int r[$];
  initial begin
    r = q.max(x) with (x * 0.125);
    $display("max %0d", r[0]);
  end
endmodule
