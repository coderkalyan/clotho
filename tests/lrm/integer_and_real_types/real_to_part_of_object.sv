// 6.12.1, 10.7, 10.8: a real is rounded also when the target is only part of an
// object, and the rest of the object keeps its value.
module top;
  class Trio;
    int a = 7, b = 7, c = 7;
  endclass
  struct packed { logic [3:0] a, b, c; } s;
  logic [11:0] v;
  logic [3:0]  hi, lo;
  int          e [0:2];
  int          q [$];
  Trio         t;
  initial begin
    v = '1;
    v[7:4] = 2.5;
    $display("part-select %h", v);
    v[3:0] <= 4.5;
    #1 $display("nonblocking part-select %h", v);
    {hi, lo} = 18.5;
    $display("concatenation %h %h", hi, lo);
    s = '1;
    s.b = 2.5;
    $display("packed member %h", s);
    e = '{7, 7, 7};
    e[1] = 2.5;
    $display("element %0d %0d %0d", e[0], e[1], e[2]);
    t = new;
    t.b = 2.5;
    $display("property %0d %0d %0d", t.a, t.b, t.c);
    q.push_back(7);
    q.push_back(2.5);
    $display("push_back %0d %0d", q[0], q[1]);
  end
endmodule
