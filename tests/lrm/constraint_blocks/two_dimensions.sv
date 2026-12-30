// i is the first dimension (0 to 1) and j the second (0 to 2).
module top;
  class C;
    rand bit [2:0] x;
    bit a[2][3];
    constraint c { foreach (a[i, j]) x != 3 * i + j; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
