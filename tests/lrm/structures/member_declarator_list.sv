// 7.2 (Syntax 7-1): one member declaration can declare several members; a
// default or an unpacked dimension belongs to its own member only.
module t;
  struct {
    int  a = 1, b, c = 3;
    byte x, y[3], z;
  } s;

  initial begin
    s.x = 8'h10;
    s.y[0] = 8'h20;
    s.y[2] = 8'h22;
    s.z = 8'h30;
    $display("%0d %0d %0d", s.a, s.b, s.c);
    $display("%h %h %h %h", s.x, s.y[0], s.y[2], s.z);
  end
endmodule
