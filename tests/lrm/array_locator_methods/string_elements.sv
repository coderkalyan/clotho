// String elements are compared lexicographically, not as numbers (7.12.1, Table 6-9).
module top;
  string q[$] = '{"abc", "b", "ab"};
  string r[$];
  initial begin
    r = q.min();
    $display("min %s", r[0]);
    r = q.max();
    $display("max %s", r[0]);
  end
endmodule
