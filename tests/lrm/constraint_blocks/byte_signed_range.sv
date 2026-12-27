// A byte is signed (6.11.1), so `x > -5` and `x < -1` hold for -4, -3 and -2 (11.4.4). The seen
// bits are indexed by x + 4, so the bits 0, 1 and 2 are set and bit 3 is not.
module t;
  class C;
    rand byte x;
    constraint k { x > -5; x < -1; }
  endclass

  initial begin
    C c = new;
    bit [3:0] seen;
    int r;
    for (int i = 0; i < 300; i++) begin
      r = c.randomize();
      if (r) seen[c.x + 4] = 1;
    end
    $display("%b", seen);
  end
endmodule
