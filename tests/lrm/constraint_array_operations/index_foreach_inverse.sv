// In a foreach, a random element can be the index into another random array (18.5.7.1, and the
// ruling on random indexes). q[p[i]] == i for all i makes p a permutation and q its inverse.
module t;
  class C;
    rand bit [1:0] p[3], q[3];
    constraint c { foreach (p[i]) q[p[i]] == i; }
  endclass

  C c;
  bit failed, wrong;
  bit seen[64];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < 3; i++) begin
        if (c.p[i] > 2) wrong = 1;
        else if (c.q[c.p[i]] != i) wrong = 1;
      end
      seen[{c.p[0], c.p[1], c.p[2]}] = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong: %0d", wrong);
    $write("p:");
    foreach (seen[k]) if (seen[k]) $write(" %0d%0d%0d", k / 16, (k / 4) % 4, k % 4);
    $write("\n");
  end
endmodule
