// 10.9.2: a key of a structure pattern is a member name even if a constant in scope has that name.
module top;
  localparam int x = 1;
  struct { int x; int y; } s;
  initial begin
    s = '{y:6, x:5};
    $display("x=%0d y=%0d", s.x, s.y);
  end
endmodule
