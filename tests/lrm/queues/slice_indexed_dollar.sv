// 7.10.1, 7.4.6, 6.20.7: $ can be the base of an indexed slice of a queue.
module top;
  int q[$] = {10, 20, 30, 40, 50};
  int r[$];

  initial begin
    r = q[$ -: 3];
    $display("%0d: %0d %0d %0d", r.size(), r[0], r[1], r[2]);
  end
endmodule
