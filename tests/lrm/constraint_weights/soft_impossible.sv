// A call with soft constraints only cannot fail, not even if one can never be true (18.5.13.1).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { soft x > 3; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000)
      if (c.randomize() == 1) seen[c.x] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
