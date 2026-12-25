// 23.5: an extern declaration inside a module shall match the outermost module it describes.
// Both declarations are on one line, as either could be reported.
module top; extern module sub(input logic a, input logic b); endmodule module sub(input logic a); endmodule
