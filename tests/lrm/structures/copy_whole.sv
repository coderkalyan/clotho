// 7.2.2: a structure is assigned as a whole, nested members and arrays
// included, and the copy is independent of the original.
module t;
  typedef struct {
    int    a;
    string s;
    struct {
      int p;
      int q[2];
    } n;
  } st;
  st x, y;

  initial begin
    x.a = 1;
    x.s = "one";
    x.n.p = 2;
    x.n.q[0] = 3;
    x.n.q[1] = 4;
    y = x;
    x.a = 10;
    x.s = "ten";
    x.n.p = 20;
    x.n.q[1] = 40;
    $display("%0d %s %0d %0d %0d", y.a, y.s, y.n.p, y.n.q[0], y.n.q[1]);
    $display("%0d %s %0d %0d %0d", x.a, x.s, x.n.p, x.n.q[0], x.n.q[1]);
  end
endmodule
