// 12.5.1: in casex, x bits of the expression and of the items are not compared.
// This is Example 2, for which the LRM gives stat2.
module top;
  logic [7:0] r = 8'b01100110, mask = 8'bx0x0x0x0;

  initial begin
    casex (r ^ mask)
      8'b001100xx: $display("stat1");
      8'b1100xx00: $display("stat2");
      8'b00xx0011: $display("stat3");
      8'bxx010100: $display("stat4");
      default:     $display("default");
    endcase
  end
endmodule
