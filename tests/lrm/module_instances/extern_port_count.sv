// 23.5: an extern declaration shall match the port list of the module, including its
// length. Both declarations are on one line, as either could be reported.
extern module sub(input logic a); module sub(input logic a, input logic b); endmodule
