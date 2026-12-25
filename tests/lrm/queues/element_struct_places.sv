// 7.10, 7.2, 8.5: a member of a struct element is written in place when the queue is itself
// a struct member or a class property.
module top;
  typedef struct {
    int a;
    int b;
  } pair_t;
  typedef struct {
    pair_t q[$];
    int n;
  } outer_t;

  class Holder;
    pair_t q[$];
  endclass

  outer_t o;
  Holder c;

  initial begin
    o.q.push_back('{3, 30});
    o.q[0].a = 4;
    $display("member %0d: %0d %0d", o.q.size(), o.q[0].a, o.q[0].b);
    c = new;
    c.q.push_back('{1, 10});
    c.q[0].a = 9;
    $display("property %0d: %0d %0d", c.q.size(), c.q[0].a, c.q[0].b);
  end
endmodule
