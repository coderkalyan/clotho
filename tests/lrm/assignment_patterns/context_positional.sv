// 10.9.1, 10.9.2: a positional expression is evaluated as in an assignment to its element or member.
module top;
  bit [7:0] x = 200, y = 100;
  int a [2];
  struct { int m; int n; } s;
  initial begin
    a = '{x + y, 4'shf};
    $display("%0d %0d", a[0], a[1]);
    s = '{x + y, 4'shf};
    $display("%0d %0d", s.m, s.n);
  end
endmodule
