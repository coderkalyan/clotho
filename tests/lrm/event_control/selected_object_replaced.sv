// 9.4.2, example @(p.status): when another object takes the place of the one
// that q[0] selects, the wait is for that one. An equal value is no event.
class Item;
  bit raised;
endclass

module top;
  Item q [$];
  Item first, other;

  initial begin
    first = new;
    other = new;
    q.push_back(first);

    fork
      forever @(q[0].raised) $display("queue at %0d", $time);
    join_none

    #3 q.push_front(other);  // equal value
    #1 first.raised = 1;     // now q[1]
    #1 other.raised = 1;     // t=5
  end
endmodule
