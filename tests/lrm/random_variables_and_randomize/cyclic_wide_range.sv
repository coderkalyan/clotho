// An unconstrained 32-bit randc variable uses its whole declared range:
// every bit takes both values.
module t;
  class C;
    randc bit [31:0] x;
  endclass

  C c;
  bit [31:0] ones, zeros;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (200) begin
      void'(c.randomize());
      ones = ones | c.x;
      zeros = zeros | ~c.x;
    end
    verdict("bits set", ones == 32'hffff_ffff);
    verdict("bits clear", zeros == 32'hffff_ffff);
  end
endmodule
