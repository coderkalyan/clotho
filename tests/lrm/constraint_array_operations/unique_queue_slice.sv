// A slice of a queue that reaches past its last element ends there, and one that starts past it
// is empty (7.10.1). A unique group over the slice has only those elements (18.5.4).
module t;
  class C;
    rand bit [1:0] q[$];
    constraint size { q.size() inside {[0:4]}; }
    constraint u { unique {q[1:3]}; }
  endclass

  C c;
  bit failed, repeated, first_repeats;
  bit seen[8];

  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 1; i < c.q.size(); i++) begin
        for (int j = 1; j < i; j++) if (c.q[i] == c.q[j]) repeated = 1;
        if (c.q[0] == c.q[i]) first_repeats = 1;
      end
      if (c.q.size() < 8) seen[c.q.size()] = 1;
    end
    $display("failed: %0d", failed);
    $display("repeated value in slice: %0d", repeated);
    $display("q[0] can equal another: %0d", first_repeats);
    $write("sizes:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
