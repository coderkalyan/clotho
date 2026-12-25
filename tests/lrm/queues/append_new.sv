// 7.10.1, 7.5.1: assigning new[] to element $+1 of a queue of dynamic arrays is a
// write like any other and appends the array.
module top;
  int q[$][];

  initial begin
    q[$+1] = new[2];
    q[$+1] = new[3];
    $display("%0d: sizes %0d %0d", q.size(), q[0].size(), q[1].size());
  end
endmodule
