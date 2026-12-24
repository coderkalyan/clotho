// 12.5.1: casex does not compare z bits either, in the expression (bit 1) or
// in an item (bit 0).
module top;
  logic [2:0] v = 3'b1z0;

  initial begin
    casex (v)
      3'b00?:  $display("00?");
      3'b10?:  $display("10?");
      default: $display("default");
    endcase
  end
endmodule
