// 8.6, 8.7: a constructor that constructs its own class keeps its object, its
// argument and its variables across the inner construction.
class C;
  int depth;
  int after;
  C child;
  function new(int n);
    int mine;
    mine = n * 10;
    if (n > 0) child = new(n - 1);
    depth = n;
    after = mine;
  endfunction
endclass

module top;
  C c;
  initial begin
    c = new(2);
    $display("depth %0d %0d %0d", c.depth, c.child.depth, c.child.child.depth);
    $display("after %0d %0d %0d", c.after, c.child.after, c.child.child.after);
  end
endmodule
