// 11.2.2: structures are compared with == and != over all their members,
// strings, reals, arrays and nested structures included.
module t;
  typedef struct {
    byte   a;
    string s;
    real   r;
    struct {
      int q[2];
    } n;
    int    z;
  } st;
  st x, y;

  initial begin
    x.a = 1;
    x.s = "one";
    x.r = 1.5;
    x.n.q[0] = 2;
    x.n.q[1] = 3;
    x.z = 4;
    y = x;
    $display("equal %b %b", x == y, x != y);
    y.s = "two";
    $display("string %b %b", x == y, x != y);
    y = x;
    y.r = 1.25;
    $display("real %b %b", x == y, x != y);
    y = x;
    y.n.q[1] = 5;
    $display("nested array %b %b", x == y, x != y);
    y = x;
    y.z = 6;
    $display("last %b %b", x == y, x != y);
  end
endmodule
