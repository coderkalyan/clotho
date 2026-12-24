// 7.8, 7.8.7: nested elements can be strings, structs and class handles.
module top;
  class C;
    int v;
  endclass
  typedef struct {
    int x, y;
  } st_t;
  string n[int][int];
  st_t s[int][int];
  C h[int][int];
  C c;
  initial begin
    n[1][2] = "ab";
    $display("string num %0d value %s", n[1].num(), n[1][2]);
    s[1][2] = '{3, 4};
    $display("struct num %0d value %0d %0d", s[1].num(), s[1][2].x, s[1][2].y);
    c = new;
    h[1][2] = c;
    c.v = 6;
    $display("class num %0d value %0d", h[1].num(), h[1][2].v);
  end
endmodule
