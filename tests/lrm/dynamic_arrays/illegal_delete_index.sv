// 7.5.3: delete() of a dynamic array has no argument, unlike that of a queue.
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
    d = new[3](e);
    d.delete(2);
    e = new[3](d);
    y = (d == e);
    $display("%0d %0d %0d %0d", m[0].size(), m[0][1].size(), e.size(), y);
  end
endmodule
