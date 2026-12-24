// 3.12.1: $unit:: does not add the ability to refer to a later item.
module top;
  initial $display("b %0d", $unit::b);
endmodule

int b = 3;
