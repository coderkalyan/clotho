// logic [7:0] has 8 bits but is a 4-state type, so an array of it is not one of byte.
module swrite_to_logic_array;
  logic [7:0] a [0:3];
  initial $swrite(a, "1234");
endmodule
