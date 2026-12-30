// The expression that gives the object is evaluated before the hook runs, and the block reads
// the caller's variables after it. It sees what the expression changed, once for each call
// (18.6.2, 18.7).
module t;
  class C;
    rand bit [15:0] x, y;
  endclass

  C c;
  int lim = 100;
  int ret;

  function automatic C pick();
    lim = lim + 10;
    return c;
  endfunction

  initial begin
    c = new;
    repeat (2) begin
      ret = pick().randomize() with { x == lim; y == x + 1; };
      $display("returned %0d: %0d %0d, lim %0d", ret, c.x, c.y, lim);
    end
  end
endmodule
