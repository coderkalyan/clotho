// 7.12.3: and() is the bitwise AND of the elements, or of the with values.
module top;
  logic [3:0] a[] = '{4'b1110, 4'b0111, 4'b1111};
  logic [3:0] y;
  initial begin
    y = a.and();
    $display("plain %b", y);
    y = a.and() with (item | 4'b0001);
    $display("with %b", y);
  end
endmodule
