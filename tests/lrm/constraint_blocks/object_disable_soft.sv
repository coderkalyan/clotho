// disable soft in the container discards the soft constraint of a contained object, which has a
// lower priority. The other contained object keeps its own (18.5.13.1, 18.5.13.2; question 3 of
// soft-details).
module t;
  class Inner;
    rand bit [3:0] v;
    constraint c { soft v == 2; }
  endclass

  class Outer;
    rand Inner a, b;
    constraint c { disable soft a.v; }
  endclass

  Outer o;
  int failures;
  bit b_wrong;
  bit [15:0] seen;

  // A value of a.v is missing after 1000 calls with probability below 1e-26.
  initial begin
    o = new;
    o.a = new;
    o.b = new;
    repeat (1000) begin
      if (o.randomize() != 1) failures++;
      if (o.b.v != 2) b_wrong = 1;
      seen[o.a.v] = 1;
    end
    $display("failures: %0d", failures);
    $display("a.v seen: %b", seen);
    $display("b.v: %s", b_wrong ? "wrong" : "ok");
  end
endmodule
