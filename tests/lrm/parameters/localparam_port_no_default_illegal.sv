// 6.20.1 footnote 22: a localparam in a parameter port list shall have a value.
module top #(parameter int A = 1, localparam int B);
endmodule
