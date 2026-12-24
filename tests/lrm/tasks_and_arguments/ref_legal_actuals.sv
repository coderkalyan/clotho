module top;
  class C;
    int p;
  endclass
  typedef struct {
    int m;
  } record_t;
  C c = new;
  record_t s;
  int a[2][2];
  int d[];
  int h[int];
  int q[$];
  task automatic add_one(ref int r);
    r = r + 1;
    #5;
  endtask
  initial begin
    c.p = 10;
    s.m = 20;
    a[1][0] = 30;
    d = new[2];
    d[1] = 60;
    h[7] = 40;
    q.push_back(50);
    #2;
    add_one(c.p);
    add_one(s.m);
    add_one(a[1][0]);
    add_one(d[1]);
    add_one(h[7]);
    add_one(q[0]);
  end
  initial #1 @(c.p) $display("property %0d at %0d", c.p, $time);
  initial #1 @(s.m) $display("member %0d at %0d", s.m, $time);
  initial #1 @(a[1][0]) $display("fixed element %0d at %0d", a[1][0], $time);
  initial #1 @(d[1]) $display("dynamic element %0d at %0d", d[1], $time);
  initial #1 @(h[7]) $display("associative element %0d at %0d", h[7], $time);
  initial #1 @(q[0]) $display("queue element %0d at %0d", q[0], $time);
endmodule
