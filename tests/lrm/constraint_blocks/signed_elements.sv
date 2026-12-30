// A negative element keeps its sign: x < -2 leaves -8 to -3.
module top;
  class C;
    rand bit signed [3:0] x;
    int q[$] = {3, -2, 5};
    constraint c { foreach (q[i]) x < q[i]; }
  endclass

  C c;
  bit [15:0] seen;  // bit n is x = n - 8
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x + 8] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
