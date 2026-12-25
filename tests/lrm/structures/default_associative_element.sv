// 7.8.7, 7.2.2: writing a member of a nonexistent associative array element
// allocates the element with its default member values, then writes the member.
module t;
  typedef struct {
    int x = 1, y = 2;
  } xy_t;
  xy_t b[int];

  initial begin
    b[2].x = 5;
    $display("%0d %0d", b[2].x, b[2].y);
    b[7].y++;
    $display("%0d %0d", b[7].x, b[7].y);
    $display("%0d", b.num());
  end
endmodule
