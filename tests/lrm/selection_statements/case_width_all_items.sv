// 12.5: the longest of all the expressions sets the length of every one, so
// a + b is evaluated in 8 bits even when compared with the 4-bit item.
module top;
  logic [3:0] a = 4'd15, b = 4'd1;

  initial begin
    case (a + b)
      4'd0:    $display("sum in 4 bits");
      8'd16:   $display("sum in 8 bits");
      default: $display("default");
    endcase
  end
endmodule
