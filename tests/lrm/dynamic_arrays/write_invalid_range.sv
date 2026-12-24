// 7.4.5: a write past the end, at a negative index or to an empty array does nothing: the
// array does not grow, and the value does not turn up when it grows later (7.5.1).
module test;
  int d[];
  int e[];
  int i;
  initial begin
    d = new[2];
    d[0] = 1;
    d[1] = 2;
    i = 2;
    d[i] = 9;
    $display("past %0d: %0d %0d", d.size(), d[0], d[1]);
    d = new[3](d);
    $display("grown %0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
    i = -1;
    d[i] = 9;
    $display("negative %0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
    i = 0;
    e[i] = 9;
    $display("empty %0d", e.size());
  end
endmodule
