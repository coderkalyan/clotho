// 7.4.5, 11.5.1, 7.6: slices of arrays whose bounds go below zero, at constant and variable
// positions, read and written.
module top;
  int up [-1:1] = '{10, 20, 30};
  int down [1:-1] = '{1, 2, 3};
  int two [0:1] = '{5, 6};
  int r [0:1];
  int i;
  initial begin
    r = up[-1:0];
    $display("up[-1:0] %0d %0d", r[0], r[1]);
    i = -1;
    r = up[i +: 2];
    $display("up[-1+:2] %0d %0d", r[0], r[1]);
    i = 1;
    r = up[i -: 2];
    $display("up[1-:2] %0d %0d", r[0], r[1]);
    r = down[0:-1];
    $display("down[0:-1] %0d %0d", r[0], r[1]);
    i = -1;
    r = down[i +: 2];
    $display("down[-1+:2] %0d %0d", r[0], r[1]);
    i = 1;
    r = down[i -: 2];
    $display("down[1-:2] %0d %0d", r[0], r[1]);
    up[-1:0] = '{7, 8};
    $display("write up[-1:0] %0d %0d %0d", up[-1], up[0], up[1]);
    i = 0;
    up[i +: 2] = two;
    $display("write up[0+:2] %0d %0d %0d", up[-1], up[0], up[1]);
    down[0:-1] = two;
    $display("write down[0:-1] %0d %0d %0d", down[1], down[0], down[-1]);
  end
endmodule
