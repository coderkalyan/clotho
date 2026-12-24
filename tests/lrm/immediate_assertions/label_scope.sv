// 16.3: a label creates a named block around the assertion, which %m shows under the instance that
// executes it; without a label there is no scope.
module leaf;
  int n;
  function void check();
    a1: assert (n == 0) else $display("%m %0d", n);
  endfunction
endmodule
module top;
  logic t = 1;
  leaf u1 ();
  if (1) begin : g
    leaf u2 ();
  end
  initial begin
    assert (t) $display("%m");
    a1: assert (t) $display("%m");
    a2: assert (!t) else $display("%m");
    a3: assume (!t) else $display("%m");
    c1: cover (t) $display("%m");
    a4: assert (t) begin : inner
      $display("%m");
    end
    begin : blk
      a5: assert (t) $display("%m");
    end
    u1.n = 1;
    g.u2.n = 2;
    u1.check();
    g.u2.check();
  end
endmodule
