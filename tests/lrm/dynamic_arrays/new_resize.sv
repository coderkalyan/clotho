// 7.5.1, 7.5.2: an array used as its own initialization expression keeps its contents;
// elements dropped by shrinking do not come back when it grows again.
module test;
  int d[];
  initial begin
    d = new[2];
    d[0] = 1;
    d[1] = 2;
    d = new[d.size() * 2](d);
    $display("%0d: %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3]);
    d = new[1](d);
    $display("%0d: %0d", d.size(), d[0]);
    d = new[2](d);
    $display("%0d: %0d %0d", d.size(), d[0], d[1]);
  end
endmodule
