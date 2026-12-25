// 7.2: structures as queue elements are values: the queue holds copies, and a
// member of an element can be written in place.
module t;
  typedef struct {
    int a;
    int b;
  } st;
  st q[$];
  st x;

  initial begin
    x.a = 1;
    x.b = 2;
    q.push_back(x);
    x.a = 3;
    q.push_back(x);
    q[0].b = 20;
    $display("%0d %0d %0d %0d", q[0].a, q[0].b, q[1].a, q[1].b);
    x = q.pop_front();
    q[0].a = 30;
    $display("%0d %0d %0d", x.a, x.b, q[0].a);
  end
endmodule
