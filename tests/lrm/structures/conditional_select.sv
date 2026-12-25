// 11.4.11, 11.2.2: the conditional operator can select between structures, and
// its result can be an operand of a comparison.
module t;
  typedef struct {
    int    a;
    string s;
  } st;
  st x, y, r;
  bit sel;

  initial begin
    x.a = 1;
    x.s = "one";
    y.a = 2;
    y.s = "two";
    sel = 1;
    r = sel ? x : y;
    $display("true %0d %s", r.a, r.s);
    sel = 0;
    r = sel ? x : y;
    $display("false %0d %s", r.a, r.s);
    $display("compared %b %b", (sel ? x : y) == y, (sel ? x : y) === x);
  end
endmodule
