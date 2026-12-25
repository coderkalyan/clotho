// 7.2.2, 13.5: whole structures are passed through output and inout arguments.
module t;
  typedef struct {
    int    a;
    string s;
  } st;
  st x, y;

  task automatic make(input int n, output st o);
    o.a = n;
    o.s = "made";
  endtask

  task automatic swap(inout st p, inout st q);
    st tmp;
    tmp = p;
    p = q;
    q = tmp;
  endtask

  initial begin
    make(5, x);
    $display("%0d %s", x.a, x.s);
    y.a = 6;
    y.s = "other";
    swap(x, y);
    $display("%0d %s %0d %s", x.a, x.s, y.a, y.s);
  end
endmodule
