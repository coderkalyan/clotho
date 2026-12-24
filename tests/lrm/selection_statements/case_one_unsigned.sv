// 12.5: one unsigned item makes all the expressions unsigned, so v is
// zero-extended to 8'h0f also when compared with the signed item.
module top;
  logic signed [3:0] v     = -1;
  logic signed [7:0] minus = -1;
  logic        [7:0] other = 8'h0f;

  initial begin
    case (v)
      minus:   $display("sign-extended");
      other:   $display("zero-extended");
      default: $display("default");
    endcase
  end
endmodule
