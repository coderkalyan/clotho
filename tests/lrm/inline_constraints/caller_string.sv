// A comparison of strings can be part of a constraint if it has no random variables. The
// block can use a string of the caller in this way (18.3, 18.7).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  C c;
  string mode;
  int ret;

  initial begin
    c = new;
    mode = "fast";
    repeat (2) begin
      ret = c.randomize() with { if (mode == "fast") x == 100; else x == 200; };
      $display("%s: %0d, %0d", mode, ret, c.x);
      mode = "slow";
    end
  end
endmodule
