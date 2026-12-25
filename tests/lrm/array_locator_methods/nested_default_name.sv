// In a nested call without a name, item is the element of the inner array (7.12).
module top;
  int m[3][3] = '{'{5, 0, 7}, '{8, 9, 2}, '{2, 1, 0}};
  int r[$];
  initial begin
    r = m.find_index() with (item.find() with (item > 5).size() == 2);
    $display("size %0d row %0d", r.size(), r[0]);
  end
endmodule
