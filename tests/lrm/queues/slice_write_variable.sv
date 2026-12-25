// 7.10.1: the bounds of a queue slice need not be constant, also when the slice is
// the target of an assignment.
module top;
  int q[$] = {1, 2, 3, 4};
  int p[$] = {7, 8};
  int a, b;

  initial begin
    a = 1;
    b = 2;
    q[a:b] = p;
    $display("%0d: %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3]);
  end
endmodule
