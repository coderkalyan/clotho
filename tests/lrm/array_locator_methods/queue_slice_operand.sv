// A queue slice is a queue of its own, so its indices start at 0 (7.12.1, 7.10.1).
module top;
  int q[$] = '{10, 20, 30};
  int r[$];
  initial begin
    r = q[1:$].find_index(x) with (x == 30);
    $display("size %0d index %0d", r.size(), r[0]);
  end
endmodule
