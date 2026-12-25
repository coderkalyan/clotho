// Every locator on an empty queue or dynamic array gives an empty queue (7.12.1).
module top;
  int q[$];
  int d[];
  int r[$];
  initial begin
    r = '{7};
    r = q.min();
    $display("min %0d", r.size());
    r = '{7};
    r = q.max();
    $display("max %0d", r.size());
    r = '{7};
    r = q.unique();
    $display("unique %0d", r.size());
    r = '{7};
    r = q.unique_index();
    $display("unique_index %0d", r.size());
    r = '{7};
    r = q.find_first(x) with (1);
    $display("find_first %0d", r.size());
    r = '{7};
    r = d.min();
    $display("dynamic min %0d", r.size());
  end
endmodule
