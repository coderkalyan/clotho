// 4.9.3, 7.6: a slice is assigned as a whole, so an overlapping source slice
// supplies its old elements whichever way the copy moves.
module top;
  int up [0:3];
  int down [0:3];

  initial begin
    up = '{1, 2, 3, 4};
    up[1:3] = up[0:2];
    $display("up %0d %0d %0d %0d", up[0], up[1], up[2], up[3]);

    down = '{1, 2, 3, 4};
    down[0:2] = down[1:3];
    $display("down %0d %0d %0d %0d", down[0], down[1], down[2], down[3]);
  end
endmodule
