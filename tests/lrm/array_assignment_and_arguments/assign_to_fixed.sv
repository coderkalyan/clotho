module top;
  int f [2:0];
  int m [2][3:1];
  string s [2];
  int d [];
  int q [$];
  string ds [];
  initial begin
    d = '{4, 5, 6};
    f = d;
    $display("from dynamic: %0d %0d %0d", f[2], f[1], f[0]);
    q = '{7, 8, 9};
    f = q;
    $display("from queue: %0d %0d %0d", f[2], f[1], f[0]);
    m[0] = '{1, 2, 3};
    m[1] = d;
    $display("row 0: %0d %0d %0d", m[0][3], m[0][2], m[0][1]);
    $display("row 1: %0d %0d %0d", m[1][3], m[1][2], m[1][1]);
    ds = '{"ab", "cde"};
    s = ds;
    $display("strings: %s %s", s[0], s[1]);
    $finish;
  end
endmodule
