// 7.8.7: writing one member of a nonexistent struct element allocates it, the other
// members at the struct's initial values or at the array's user-specified default.
module top;
  typedef struct {
    int x = 1, y = 2;
  } xy_t;
  xy_t b[int];
  xy_t d[int] = '{default: xy_t'{3, 4}};
  initial begin
    b[2].x = 5;
    $display("= %0d %0d num %0d", b[2].x, b[2].y, b.num());
    b[7].y++;
    $display("++ %0d %0d num %0d", b[7].x, b[7].y, b.num());
    d[7].y = 9;
    $display("user default %0d %0d", d[7].x, d[7].y);
  end
endmodule
