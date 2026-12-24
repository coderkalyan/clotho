// 8.7: the variable is assigned when the constructor has returned. Until then
// the arguments and the constructor see its old handle.
module top;
  class Node;
    int v;
    Node prev;
    int seen;
    function new(int v, Node prev);
      this.v = v;
      this.prev = prev;
      seen = current_value();
    endfunction
  endclass

  Node cur;

  function int current_value();
    if (cur == null) return -1;
    return cur.v;
  endfunction

  initial begin
    cur = new(1, cur);
    $display("first: seen %0d, prev is null %0d", cur.seen, cur.prev == null);
    cur = new(2, cur);
    $display("second: seen %0d, prev %0d", cur.seen, cur.prev.v);
    cur = new(3, cur);
    $display("third: seen %0d, chain %0d %0d %0d", cur.seen, cur.v, cur.prev.v,
             cur.prev.prev.v);
  end
endmodule
