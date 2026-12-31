// An inline disable soft discards the soft constraints of the class for that call only
// (18.5.13.2, 18.5.13.1, 18.7).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { soft x == 1; }
  endclass

  C c;
  bit inline_seen[4], plain_seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if ((c.randomize() with { disable soft x; }) != 1) failed = 1;
      inline_seen[c.x] = 1;
      if (c.randomize() != 1) failed = 1;
      plain_seen[c.x] = 1;
    end
    if (failed) $display("a call failed");
    $write("inline:");
    foreach (inline_seen[i]) if (inline_seen[i]) $write(" %0d", i);
    $write("\nplain:");
    foreach (plain_seen[i]) if (plain_seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
