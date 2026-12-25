// On a row of a two-dimensional array the indices are those of the row's dimension (7.12.1).
module top;
  int m[2][4:2] = '{'{1, 2, 3}, '{4, 5, 6}};
  int r[$];
  initial begin
    r = m[1].find_index(x) with (x == 4);
    $display("size %0d index %0d", r.size(), r[0]);
  end
endmodule
