// Ruling on 6.21: the bits of an object are its properties, which only procedural code can refer to.
module top;
  class C;
    byte a = 1;
  endclass
  C h = new;
  wire [7:0] x;
  assign x = {>>{h}};
endmodule
