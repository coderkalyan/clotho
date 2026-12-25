// A $ bound is the lowest or highest value of the type on the left of inside, which is
// negative for a signed type (11.4.13).
module t;
  class C;
    rand bit signed [3:0] s;
    constraint c { s inside {[$:-6], [6:$]}; }
  endclass

  C c;
  bit seen[16];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.s + 8] = 1;
    end
    $display("failed: %0d", failed);
    $write("s:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i - 8);
    $write("\n");
  end
endmodule
