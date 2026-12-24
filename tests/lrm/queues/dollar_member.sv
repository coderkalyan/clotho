// 7.10: $ and the methods work on a queue that is a member of a struct or a class.
module top;
  typedef struct {
    int n;
    int q[$];
  } holder_t;

  class Holder;
    int q[$];
  endclass

  holder_t s;
  Holder c;
  int v;

  initial begin
    s.q = {1, 2, 3};
    s.q.push_back(4);
    s.q[$] = 40;
    $display("struct %0d: %0d %0d", s.q.size(), s.q[2], s.q[$]);
    c = new;
    c.q.push_back(5);
    c.q.push_front(6);
    c.q[$] = 50;
    $display("class %0d: %0d %0d", c.q.size(), c.q[0], c.q[$]);
    v = c.q.pop_back();
    $display("class popped %0d left %0d: %0d", v, c.q.size(), c.q[0]);
  end
endmodule
