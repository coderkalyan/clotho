// 6.24.3: a declared property of a covergroup type has no bits, so its class is not a
// bit-stream type.
module top;
  covergroup cg_t;
  endgroup

  class C;
    byte a;
    cg_t c1;
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", $bits(c));
  end
endmodule
