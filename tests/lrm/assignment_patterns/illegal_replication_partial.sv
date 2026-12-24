// 10.9.1: a replication shall represent an entire dimension, so it cannot be one item among others.
module top;
  int a [3];
  initial begin
    a = '{2{1}, 3};
    $display("%0d %0d %0d", a[0], a[1], a[2]);
  end
endmodule
