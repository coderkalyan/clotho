// disable soft can name one element of an array. The soft constraints on the other elements stay
// (18.5.13.2: a select in constraint_primary).
module t;
  class C;
    rand bit [1:0] a[2];
    constraint c { soft a[0] == 1; soft a[1] == 2; disable soft a[0]; }
  endclass

  C c;
  bit seen_0[4], seen_1[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen_0[c.a[0]] = 1;
      seen_1[c.a[1]] = 1;
    end
    if (failed) $display("a call failed");
    $write("a[0]:");
    foreach (seen_0[i]) if (seen_0[i]) $write(" %0d", i);
    $write("\na[1]:");
    foreach (seen_1[i]) if (seen_1[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
