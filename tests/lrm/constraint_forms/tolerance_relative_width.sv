// The product in a relative tolerance has the larger width of its operands, here the 32 bits of
// the percentage. It is 250 and the tolerance 2, although the center has 4 bits
// (11.4.13, 11.6.1).
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] a;
    constraint c { x inside {[a +%- 25]}; }
  endclass

  C c;
  bit seen[16];
  bit failed;

  initial begin
    c = new;
    c.a = 10;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
