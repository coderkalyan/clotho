// A string is iterated as bytes 0 to N-1. "A" is 65, so the offsets are
// 0, 2, 3, 5 and 7.
module top;
  class C;
    rand bit [2:0] x;
    string s = "ACDFH";
    constraint c { foreach (s[i]) x != s[i] - 65; }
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
