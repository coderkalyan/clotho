// The x in the loop body is the same variable as the x in another block.
module top;
  class C;
    rand bit [3:0] x, y;
    int q[$] = {2, 5, 3};
    constraint link { x + y == 9; }
    constraint c { foreach (q[i]) x > q[i]; }
  endclass

  C c;
  bit [15:0] seen;
  int fails, unlinked;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      if (c.x + c.y != 9) unlinked++;
      seen[c.x] = 1;
    end
    $display("fails=%0d unlinked=%0d seen=%b", fails, unlinked, seen);
  end
endmodule
