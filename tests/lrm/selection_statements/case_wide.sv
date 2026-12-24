// 12.5: every bit of a value wider than 64 bits is compared.
module top;
  logic [99:0] v = 100'h1_0000_0000_0000_0000_0005;

  initial begin
    case (v)
      100'h0_0000_0000_0000_0000_0005: $display("low bits only");
      100'h1_0000_0000_0000_0000_0005: $display("all bits");
      default:                         $display("default");
    endcase
  end
endmodule
