// 9.4.2, by ruling: a method's result that changes and changes back in the same
// time step is an event. How often a repeated wait runs is left open (4.7), so
// these waits are made once.
class Item;
  int x;

  function int twice();
    return 2 * x;
  endfunction
endclass

module top;
  Item r = new;
  int q [$];

  initial @(q.size()) $display("queue size at %0d", $time);
  initial @(r.twice()) $display("method at %0d", $time);

  initial begin
    #1 q.push_back(1);
    void'(q.pop_back());
    #1 r.x = 1;
    r.x = 0;
  end
endmodule
