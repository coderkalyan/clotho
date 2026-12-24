// 12.5.1: z bits of the case expression are not compared either.
module top;
  logic [3:0] v = 4'b1zz0;

  initial begin
    casez (v)
      4'b0110: $display("0110");
      4'b1010: $display("1010");
      default: $display("default");
    endcase
  end
endmodule
