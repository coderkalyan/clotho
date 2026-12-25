// 7.5.1: an unpacked array concatenation as the initialization expression takes the type
// of the target. 10.8 does not list this context; that it is legal is ruling D9.
module test;
  int d[];
  int x;
  int y;
  initial begin
    x = 4;
    y = 5;
    d = new[3]({x, y});
    $display("%0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
  end
endmodule
