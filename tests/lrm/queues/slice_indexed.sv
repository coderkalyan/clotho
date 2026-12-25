// 7.10.1, 7.4.6: a queue supports the constant-width slices of fixed-size arrays,
// +: upward and -: downward from the base, with the elements in queue order.
module top;
  int q[$] = {10, 20, 30, 40, 50};
  int r[$];
  int i;

  initial begin
    i = 1;
    r = q[i+:2];
    $display("up %0d: %0d %0d", r.size(), r[0], r[1]);
    i = 3;
    r = q[i-:2];
    $display("down %0d: %0d %0d", r.size(), r[0], r[1]);
  end
endmodule
