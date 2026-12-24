// 7.10.1, 11.5.1: a -: slice with an x base has unknown bounds, so it is empty.
module top;
  int q[$] = {10, 20, 30, 40};
  int r[$] = {1};
  integer x = 'x;

  initial begin
    r = q[x -: 2];
    $display("size %0d", r.size());
  end
endmodule
