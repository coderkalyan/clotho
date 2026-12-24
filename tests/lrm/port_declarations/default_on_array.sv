// Only a singular input port can have a default value, so not an unpacked array.
module m(input logic a [1:0] = '{1'b1, 1'b0}); endmodule
