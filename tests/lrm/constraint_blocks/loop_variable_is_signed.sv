// The loop variable of a dynamic array is an int, so i - 1 is negative for i = 0.
module top;
  class C;
    rand bit [2:0] x;
    bit d[];
    constraint c { foreach (d[i]) (i - 1 < 0) -> x == 5; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.d = new[3];
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
