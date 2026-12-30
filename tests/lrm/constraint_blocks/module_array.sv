// The array is a variable of the enclosing module.
module top;
  int used[$] = {1, 2};

  class C;
    rand bit [2:0] x;
    constraint c { foreach (used[i]) x != used[i]; }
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
