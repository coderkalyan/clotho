// The size chosen in the call is state in a constraint on an element, so a condition on it is a
// guard that removes the constraint when the array is too short (18.5.12, ruling).
module t;
  class C;
    rand bit [3:0] d[];
    constraint size { d.size() inside {[1:4]}; }
    constraint c { if (d.size() > 2) d[2] == 7; }
  endclass

  C c;
  bit failed, wrong;
  bit seen[8];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.d.size() < 8) seen[c.d.size()] = 1;
      if (c.d.size() > 2) if (c.d[2] != 7) wrong = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong: %0d", wrong);
    $write("sizes:");
    foreach (seen[k]) if (seen[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
