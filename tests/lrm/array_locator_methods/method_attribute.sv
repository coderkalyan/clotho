// An attribute may stand between the method name and its arguments (7.12, Syntax 7-5).
module top;
  int q[$] = '{3, 1};
  int r[$];
  initial begin
    r = q.find (* fast *) (x) with (x > 1);
    $display("size %0d value %0d", r.size(), r[0]);
  end
endmodule
