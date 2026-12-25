// 20.7: queue and dynamic array dimensions report the current state.
`define SHOW(name, x) \
  $display("%s: left %0d right %0d low %0d high %0d increment %0d size %0d", \
           name, $left(x), $right(x), $low(x), $high(x), $increment(x), $size(x))
module top;
  int q[$];
  int d[];
  initial begin
    `SHOW("empty queue", q);
    `SHOW("empty dynamic array", d);
    q = '{10, 20, 30};
    d = new[1];
    `SHOW("queue", q);
    `SHOW("dynamic array", d);
    void'(q.pop_front());
    `SHOW("shorter queue", q);
  end
endmodule
