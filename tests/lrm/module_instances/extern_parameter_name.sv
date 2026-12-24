// 23.5: an extern declaration shall match the parameter list of the module too.
// Both declarations are on one line, as either could be reported.
extern module sub #(parameter int P = 1) (input logic a); module sub #(parameter int Q = 1) (input logic a); endmodule
