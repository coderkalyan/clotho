// 7.10.2.2, 6.12.1: the index argument is of type integer, so a real actual is
// rounded, as in an assignment.
module top;
  int q[$] = {10, 20, 30};

  initial begin
    q.insert(1.6, 25);
    $display("%0d: %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3]);
  end
endmodule
