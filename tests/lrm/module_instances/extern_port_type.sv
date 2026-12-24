// 23.5: an extern declaration shall match the ports of the module in equivalent types.
// Both declarations are on one line, as either could be reported.
extern module sub(input logic [7:0] a); module sub(input logic [3:0] a); endmodule
