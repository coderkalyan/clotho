// No satisfying element gives an empty queue (7.12.1).
module top;
  int q[$] = '{1, 2};
  int r[$];
  initial begin
    r = '{7};
    r = q.find(x) with (x > 5);
    $display("find %0d", r.size());
    r = '{7};
    r = q.find_index(x) with (x > 5);
    $display("find_index %0d", r.size());
    r = '{7};
    r = q.find_first(x) with (x > 5);
    $display("find_first %0d", r.size());
    r = '{7};
    r = q.find_first_index(x) with (x > 5);
    $display("find_first_index %0d", r.size());
    r = '{7};
    r = q.find_last(x) with (x > 5);
    $display("find_last %0d", r.size());
    r = '{7};
    r = q.find_last_index(x) with (x > 5);
    $display("find_last_index %0d", r.size());
  end
endmodule
