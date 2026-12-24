// An iterator argument requires a with clause, also where the clause is optional (7.12).
module top;
  int q[$] = '{3, 1};
  int r[$];
  initial begin
    r = q.min(x);
    $display("min %0d", r[0]);
  end
endmodule
