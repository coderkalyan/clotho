// Only the leaf elements need equivalent types: byte and bit signed [7:0] are equivalent
// (6.22.2), and the arrays may differ in kind and size (18.5.4). Legal neighbor of
// unique_signedness and unique_four_state.
module t;
  class C;
    rand byte b[2], v;
    rand bit signed [7:0] q[$];
    constraint size { q.size() == 3; }
    constraint range {
      v inside {[-3:2]};
      foreach (b[i]) b[i] inside {[-3:2]};
      foreach (q[i]) q[i] inside {[-3:2]};
    }
    constraint u { unique {b, q, v}; }
  endclass

  C c;
  bit [5:0] used;
  bit failed, repeated;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      used = 0;
      used[c.v + 3] = 1;
      foreach (c.b[i]) used[c.b[i] + 3] = 1;
      foreach (c.q[i]) used[c.q[i] + 3] = 1;
      if (used != 6'b111111) repeated = 1;
    end
    $display("failed: %0d", failed);
    $display("repeated value: %0d", repeated);
  end
endmodule
