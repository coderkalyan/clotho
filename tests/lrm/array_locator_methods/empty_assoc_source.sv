// A locator on an empty associative array gives an empty queue (7.12.1).
module top;
  int aa[int];
  int r[$];
  initial begin
    r = '{7};
    r = aa.max();
    $display("max %0d", r.size());
    r = '{7};
    r = aa.find_last_index(x) with (1);
    $display("find_last_index %0d", r.size());
  end
endmodule
