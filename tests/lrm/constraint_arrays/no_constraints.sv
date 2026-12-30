// Without constraints, each element has a random value of its own, so all 64
// combinations of three elements occur.
module top;
  class C;
    rand bit [1:0] a[3];
  endclass

  C c;
  bit [63:0] seen;  // indexed by {a[0], a[1], a[2]}
  int fails;

  initial begin
    c = new;
    repeat (2500) begin
      if (c.randomize() != 1) fails++;
      seen[{c.a[0], c.a[1], c.a[2]}] = 1;
    end
    $display("fails=%0d seen=%h", fails, seen);
  end
endmodule
