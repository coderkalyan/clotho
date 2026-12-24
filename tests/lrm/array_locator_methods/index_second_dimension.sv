// The iterator visits dimension 1 only, so it has no index of dimension 2 (7.12.4).
module top;
  int m[2:3][5:9];
  int r[$];
  initial begin
    r = m.find_index(row) with (row.index(2) == 5);
    $display("size %0d", r.size());
  end
endmodule
