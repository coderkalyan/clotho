// 10.9.1, 10.9.2: the value of a member, index or type key is evaluated as in an assignment to
// what the key sets.
module top;
  bit [7:0] x = 200, y = 100;
  int a [2];
  struct { int m; int n; } s;
  initial begin
    s = '{m:x + y, int:y + x};
    $display("member=%0d type=%0d", s.m, s.n);
    a = '{0:x + y, 1:y + x};
    $display("index=%0d,%0d", a[0], a[1]);
  end
endmodule
