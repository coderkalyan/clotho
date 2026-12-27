// A 64-bit element is used with all its bits.
module top;
  class C;
    rand bit [63:0] x;
    bit [63:0] q[$] = {64'hABCD_0123_4567_89AB};
    constraint c { foreach (q[i]) x == q[i]; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d x=%h", ok, c.x);
  end
endmodule
