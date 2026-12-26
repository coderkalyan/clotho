// srandom() in the middle of a cycle does not change the order of the unused
// values: a copy with another seed returns them in the same order.
module t;
  class C;
    randc bit [3:0] y;
  endclass

  C p, q;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    p = new;
    void'(p.randomize());
    q = new p;
    p.srandom(1);
    q.srandom(2);
    // The 15 remaining values of the cycle.
    repeat (15) begin
      void'(p.randomize());
      void'(q.randomize());
      if (p.y != q.y) ok = 0;
    end
    verdict("same order", ok);
  end
endmodule
