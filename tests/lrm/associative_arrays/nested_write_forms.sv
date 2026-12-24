// 7.8.7: every form of write to a nested element allocates all its levels, starting
// from the initial value.
module top;
  typedef struct {
    int x = 1, y = 2;
  } xy_t;
  int m[int][int];
  bit [3:0] c[int][int];
  bit [3:0] low;
  xy_t s[int][int];
  int t[int][int][int];
  initial begin
    m[1][2] += 5;
    $display("+= num %0d value %0d", m[1].num(), m[1][2]);
    m[3][4]++;
    $display("++ num %0d value %0d", m[3].num(), m[3][4]);
    m[5][6][7:4] = 4'hA;
    $display("part-select num %0d value %0d", m[5].num(), m[5][6]);
    {c[1][2], low} = 8'hA5;
    $display("concatenation num %0d value %h %h", c[1].num(), c[1][2], low);
    s[1][2].x = 9;
    $display("member num %0d value %0d %0d", s[1].num(), s[1][2].x, s[1][2].y);
    t[1][2][3] = 7;
    $display("three levels num %0d %0d %0d value %0d", t.num(), t[1].num(),
             t[1][2].num(), t[1][2][3]);
  end
endmodule
