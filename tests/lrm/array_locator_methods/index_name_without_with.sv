// Only an iterator argument requires a with clause, not an index argument (7.12, Syntax 7-5).
module top;
  int q[$] = '{3, 1, 2};
  int r[$];
  initial begin
    r = q.min(, i);
    $display("min %0d", r[0]);
  end
endmodule
