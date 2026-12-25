// $cast of aggregates succeeds when they are assignment compatible, whatever the bounds or kind.
module top;
  int p [0:1];
  int q [2:1];
  int k [$];
  int ok;
  initial begin
    q = '{4, 5};
    ok = $cast(p, q);
    $display("bounds %0d %0d %0d", ok, p[0], p[1]);
    ok = $cast(k, q);
    $display("queue %0d %0d %0d", ok, k.size(), k[0]);
  end
endmodule
