// 7.5.1: new[] stands in place of the whole right-hand side; it is not an operand.
module test;
  int m[2][][];
  int f[3];
  integer g[];
  int d[];
  int e[];
  int y;
  initial begin
    f[1] = 6;
    g = new[3];
    m[0] = new[4];
    m[0][1] = new[2];
    d = y ? new[3] : new[2];
    d[2] = 8;
    e = new[3](d);
    y = (d == e);
    $display("%0d %0d %0d %0d", m[0].size(), m[0][1].size(), e.size(), y);
  end
endmodule
