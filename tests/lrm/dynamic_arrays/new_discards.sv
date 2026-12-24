// 7.5.1: new[] without an initialization expression preserves nothing, whether the
// size stays the same or grows.
module test;
  int d[];
  initial begin
    d = new[3];
    d[0] = 1;
    d[1] = 2;
    d[2] = 3;
    d = new[3];
    $display("%0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
    d[1] = 4;
    d = new[5];
    $display("%0d: %0d", d.size(), d[1]);
  end
endmodule
