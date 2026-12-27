// A false guard also removes a constraint that would read an x value.
module top;
  class C;
    rand bit [2:0] x;
    logic [2:0] q[$] = {3'd3, 3'bxxx, 3'd5};
    bit ok[$] = {1, 0, 1};
    constraint c { foreach (q[i]) ok[i] -> x != q[i]; }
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
