// An output port without an explicit data type is a net, which cannot be initialized.
module m(output [3:0] q = 4'h5); endmodule
