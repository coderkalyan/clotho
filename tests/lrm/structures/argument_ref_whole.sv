// 13.5.2: a structure passed by reference is shared, so each side sees a change
// by the other at once.
module t;
  typedef struct {
    int a;
    int b;
  } st;
  st s;

  task automatic update(ref st r);
    r.a = 5;
    $display("%0d %0d", s.a, s.b);
    s.b = 6;
    $display("%0d %0d", r.a, r.b);
  endtask

  initial begin
    s.a = 1;
    s.b = 2;
    update(s);
    $display("%0d %0d", s.a, s.b);
  end
endmodule
