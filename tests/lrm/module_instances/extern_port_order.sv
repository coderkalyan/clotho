// 23.5: an extern declaration shall match the ports of the module in name and position.
// Both declarations are on one line, as either could be reported.
extern module sub(input logic a, input logic b); module sub(input logic b, input logic a); endmodule
