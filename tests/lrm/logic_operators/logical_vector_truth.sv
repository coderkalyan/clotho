// 11.4.7: the logical operators use the truth value of the whole operand, not
// its bits or its lowest bit.
module t;
  logic [1:0] two = 2'b10, one = 2'b01, zero = 2'b00;
  initial begin
    $display("10 && 01: %b", two && one);
    $display("10 || 00: %b", two || zero);
    $display("10 -> 00: %b", two -> zero);
    $display("10 <-> 01: %b", two <-> one);
    $display("!10: %b", !two);
    $display("!00: %b", !zero);
  end
endmodule
