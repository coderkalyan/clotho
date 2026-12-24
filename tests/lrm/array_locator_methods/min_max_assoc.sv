// min and max of an associative array compare its elements, or their indices (7.12.1, 7.12.4).
module top;
  int aa[int];
  int r[$];
  initial begin
    aa[-7] = 20;
    aa[5] = 1;
    aa[8] = 60;
    aa[10] = 30;
    r = aa.min();
    $display("min %0d", r[0]);
    r = aa.max();
    $display("max %0d", r[0]);
    r = aa.max(x) with (-x.index);
    $display("lowest index %0d", r[0]);
  end
endmodule
