// 10.4.2, 6.21: writing a bit of an element of a dynamic array writes the element.
module top;
  logic [7:0] d [];

  initial begin
    d = new[2];
    d[0][3] <= 1'b1;
  end
endmodule
