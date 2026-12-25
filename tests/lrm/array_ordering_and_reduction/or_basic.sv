// 7.12.3: or() is the bitwise OR of the elements, or of the with values.
module top;
  logic [3:0] a[] = '{4'b0001, 4'b0100};
  logic [3:0] y;
  initial begin
    y = a.or();
    $display("plain %b", y);
    y = a.or() with (item << 1);
    $display("with %b", y);
  end
endmodule
