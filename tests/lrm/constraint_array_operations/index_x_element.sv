// An x element of a state array read through a random index excludes only the index value that
// selects it, and the call succeeds with the others (18.3, ruling). Read as 0, the x would
// differ from 7 and i could be 1.
module t;
  class C;
    rand bit [1:0] i;
    integer s[4] = '{5, 'x, 5, 7};
    constraint c { s[i] != 7; }
  endclass

  C c;
  bit failed;
  bit seen[4];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.i] = 1;
    end
    $display("failed: %0d", failed);
    $write("i:");
    foreach (seen[k]) if (seen[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
