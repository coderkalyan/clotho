// 7.8.4: an index is cast to the index type: narrowed with a possible change of
// value, or widened by the sign of the expression.
module top;
  typedef bit [4:1] unib_t;
  int a[unib_t];
  int b[byte];
  int c[int];
  unib_t u;
  byte s;
  logic signed [7:0] ls;
  logic [7:0] lu;
  logic [63:0] lw;
  initial begin
    a[18] = 1;
    void'(a.first(u));
    $display("unsigned 4 bits: %0d", u);
    b[255] = 2;
    void'(b.first(s));
    $display("signed 8 bits: %0d", s);
    ls = -3;
    lu = 253;
    lw = 9;
    c[ls] = 3;
    c[lu] = 4;
    c[lw] = 5;
    $display("logic to int: %0d %0d %0d", c.exists(-3), c.exists(253), c.exists(9));
  end
endmodule
