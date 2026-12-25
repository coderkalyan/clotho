// 13.5.2, 7.4.5, Table 7-1: a nonexistent element of a fixed-size array, or a member of one,
// passed by reference is a separate variable that starts with the value a read gives. The
// index is evaluated at the call, so writes reach no element even if it becomes valid.
module top;
  typedef struct {
    int x = 1;
    int y;
  } s_t;
  int a [4] = '{10, 11, 12, 13};
  s_t s [2];
  int i;

  task automatic bump(ref int r);
    $write("starts %0d", r);
    i = 1;
    r = 5;
    $display(" then %0d", r);
  endtask

  initial begin
    i = 7;
    bump(a[i]);
    i = 7;
    bump(s[i].x);
    $display("array %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    $display("structures %0d %0d, %0d %0d", s[0].x, s[0].y, s[1].x, s[1].y);
  end
endmodule
