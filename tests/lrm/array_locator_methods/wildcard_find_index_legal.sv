// The legal twin of wildcard_find_index: the index type is int (7.12.1).
module top;
  int aa[int];
  int r[$];
  initial begin
    aa[4] = 7;
    r = aa.find_index(x) with (x == 7);
    $display("size %0d index %0d", r.size(), r[0]);
  end
endmodule
