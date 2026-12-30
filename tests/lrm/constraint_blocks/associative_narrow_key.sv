// The loop variable has the 4-bit index type, so k + 4'd1 wraps to 0 for k = 15.
module top;
  typedef bit [3:0] nibble_t;

  class C;
    rand bit [2:0] x;
    bit m[nibble_t];
    constraint c { foreach (m[k]) (k + 4'd1 == 4'd0) -> x == 3; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    c.m[15] = 1;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
