// A soft constraint on a missing element under a random condition is discarded: the call
// succeeds, and the condition and what the constraint reads stay free (18.5.13; docs/lrm/989.md).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    bit [1:0] m[2] = '{1, 2};
    int k = 5;
    constraint c { g -> soft x == m[k]; }
  endclass

  initial begin
    C c = new;
    int ok = 0;
    bit [7:0] seen = '0;
    repeat (200) begin
      ok += c.randomize();
      seen[{c.g, c.x}] = 1;
    end
    $display("%0d %b", ok, seen);
  end
endmodule
