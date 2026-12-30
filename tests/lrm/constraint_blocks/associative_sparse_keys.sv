// The loop variable takes the keys that exist: 2, 5 and 7.
module top;
  class C;
    rand bit [2:0] x;
    int m[int];
    constraint c { foreach (m[k]) { x != k; x != m[k]; } }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.m[2] = 0;
    c.m[5] = 1;
    c.m[7] = 4;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
