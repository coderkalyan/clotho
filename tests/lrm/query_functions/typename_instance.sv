// 20.6.1 f, 6.22: each instance creates its own user-defined type, whose prefix
// is the hierarchical name of the instance.
module sub;
  typedef struct {int a;} t;
  t      v;
  string s;
  initial s = $typename(v);
endmodule

module top;
  sub u0();
  sub u1();
  initial begin
    #1;
    $display("%s", u0.s);
    $display("%s", u1.s);
  end
endmodule
