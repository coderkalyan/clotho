// The tolerance is cast to the type of the center. In 4 bits, 18 is 2 (11.4.13).
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] a;
    int b;
    constraint c { x inside {[a +/- b]}; }
  endclass

  C c;
  bit seen[16];
  bit failed;

  initial begin
    c = new;
    c.a = 10;
    c.b = 18;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
