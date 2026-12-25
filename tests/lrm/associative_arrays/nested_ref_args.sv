// 7.8.7: a nested element passed by reference or as an output is allocated at both
// levels.
module top;
  typedef struct {
    int x = 1, y = 2;
  } xy_t;
  int m[int][int];
  xy_t s[int][int];
  function automatic void set(ref int r);
    r = 5;
  endfunction
  function automatic void put(output int o);
    o = 6;
  endfunction
  initial begin
    set(m[1][2]);
    $display("ref num %0d value %0d", m[1].num(), m[1][2]);
    put(m[3][4]);
    $display("output num %0d value %0d", m[3].num(), m[3][4]);
    set(s[3][4].x);
    $display("member num %0d value %0d %0d", s[3].num(), s[3][4].x, s[3][4].y);
  end
endmodule
