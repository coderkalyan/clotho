// The bounds of an inside range can read the size of a queue, which is state: the size is the
// same in every call (11.4.13, 7.10.2).
module t;
  class C;
    rand int unsigned sel;
    int q[$];
    constraint c { sel inside {[0:q.size()-1]}; }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    c.q.push_back(7);
    c.q.push_back(8);
    c.q.push_back(9);
    repeat (300) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.sel] = 1;
    end
    $display("failed: %0d", failed);
    $write("sel:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
