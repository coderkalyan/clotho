// p -> q -> r is p -> (q -> r), which only p=1, q=1, r=0 violates (11.3.2, 18.5.5).
module t;
  class C;
    rand bit p, q, r;
    constraint c { p -> q -> r; }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[{c.p, c.q, c.r}] = 1;
    end
    $display("failed: %0d", failed);
    $write("pqr:");
    foreach (seen[i]) if (seen[i]) $write(" %3b", 3'(i));
    $write("\n");
  end
endmodule
