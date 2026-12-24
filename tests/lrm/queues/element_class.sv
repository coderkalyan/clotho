// 7.10: class elements are handles. The queue and other variables share the object,
// a copy of the queue shares it too, and null is a valid element.
module top;
  class Item;
    int v;
  endclass

  Item q[$], p[$];
  Item c, got;

  initial begin
    c = new;
    q.push_back(c);
    q.push_back(null);
    c.v = 5;
    $display("through queue %0d", q[0].v);
    p = q;
    p[0].v = 6;
    $display("through copy %0d", c.v);
    $display("null %0d of %0d", q[1] == null, q.size());
    got = q.pop_front();
    $display("same handle %0d", got == c);
  end
endmodule
