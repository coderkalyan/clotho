// 10.4.2, 4.9.4: a whole array or structure can be the target, and the value
// assigned is the one the source had when the statement executed.
module top;
  typedef struct {
    int n;
    string name;
    real r;
  } rec_t;

  int a [0:2];
  int b [0:2];
  rec_t s, t;

  initial begin
    a = '{1, 2, 3};
    b = '{0, 0, 0};
    b <= a;
    a[0] = 9;

    s.n = 1;
    s.name = "one";
    s.r = 1.5;
    t.n = 0;
    t.name = "none";
    t.r = 0.0;
    t <= s;
    s.n = 8;
    s.name = "eight";
    s.r = 8.5;

    $display("array before %0d %0d %0d", b[0], b[1], b[2]);
    $display("struct before %0d %s %0.1f", t.n, t.name, t.r);
    #1;
    $display("array after %0d %0d %0d", b[0], b[1], b[2]);
    $display("struct after %0d %s %0.1f", t.n, t.name, t.r);
  end
endmodule
