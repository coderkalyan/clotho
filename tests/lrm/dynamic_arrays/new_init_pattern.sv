// 7.5.1: an assignment pattern without a type as the initialization expression takes the
// type of the target. 10.8 does not list this context; that it is legal is ruling D9.
module test;
  int d[];
  initial begin
    d = new[3]('{1, 2});
    $display("%0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
  end
endmodule
