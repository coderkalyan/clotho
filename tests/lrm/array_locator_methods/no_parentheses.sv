// The parentheses are optional, with and without a with clause (7.12, Syntax 7-5).
module top;
  int q[$] = '{3, 1, 2};
  int r[$];
  initial begin
    r = q.min;
    $display("min %0d", r[0]);
    r = q.unique;
    $display("unique %0d", r.size());
    r = q.unique with (item % 2);
    $display("unique with %0d", r.size());
    r = q.find_first_index with (item == 2);
    $display("find_first_index %0d", r[0]);
  end
endmodule
