// 7.8.7, 6.24.2, 21.3.3, 21.3.4.3: a system call that stores its result in a
// nonexistent element allocates it.
module top;
  typedef enum {LO = 5, HI = 6} level_t;
  typedef struct {
    int x = 1, y = 2;
  } xy_t;
  level_t c[int][int];
  int n[int][int];
  string t[int][int];
  xy_t s[int];
  int status;
  initial begin
    status = $cast(c[1][2], 6);
    $display("$cast %0d num %0d value %s", status, c[1].num(), c[1][2].name());
    status = $sscanf("42", "%d", n[1][2]);
    $display("$sscanf %0d num %0d value %0d", status, n[1].num(), n[1][2]);
    $sformat(t[1][2], "v%0d", 3);
    $display("$sformat num %0d value %s", t[1].num(), t[1][2]);
    status = $sscanf("17", "%d", s[4].x);
    $display("member %0d value %0d %0d", status, s[4].x, s[4].y);
  end
endmodule
