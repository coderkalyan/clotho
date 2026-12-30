// m = 1 has one solution and m = 0 has 2**64, all equally probable, so m = 1
// does not occur in practice. If m were chosen first, it would be 1 in half of
// the calls.
module top;
  class C;
    rand bit m;
    rand bit [7:0] a[8];
    constraint c { m -> foreach (a[i]) a[i] == 0; }
  endclass

  C c;
  int fails, ones;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.m) ones++;
    end
    $display("fails=%0d ones=%0d", fails, ones);
  end
endmodule
