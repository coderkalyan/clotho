// 11.4.7: an operand with a 1 bit is nonzero whatever its x bits are; one with
// only 0 and x bits has an ambiguous truth value.
module t;
  logic [3:0] nonzero = 4'b1x00, unsure = 4'b0x00;
  logic one = 1'b1, zero = 1'b0;
  initial begin
    $display("!1x00: %b", !nonzero);
    $display("1x00 && 1: %b", nonzero && one);
    $display("0 || 1x00: %b", zero || nonzero);
    $display("!0x00: %b", !unsure);
    $display("0x00 && 1: %b", unsure && one);
    $display("0 || 0x00: %b", zero || unsure);
  end
endmodule
