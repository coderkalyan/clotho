// A slice of a dynamic array keeps its indices, unlike one of a queue (7.12.1, 7.4.5).
module top;
  int d[] = '{10, 11, 12, 13, 14};
  int r[$];
  initial begin
    r = d[2:4].find_index(x) with (x == 13);
    $display("size %0d index %0d", r.size(), r[0]);
  end
endmodule
