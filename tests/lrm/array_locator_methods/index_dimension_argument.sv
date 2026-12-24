// Dimension 1 of index is the slowest varying one, and the default (7.12.4).
module top;
  int m[2:3][5:9];
  int r[$];
  initial begin
    r = m.find_index(row) with (row.index(1) == 3);
    $display("index(1): size %0d index %0d", r.size(), r[0]);
    r = m.find_index(row) with (row.index() == 3);
    $display("index(): size %0d index %0d", r.size(), r[0]);
  end
endmodule
