// 23.5, 25.4: an extern interface declaration must match the interface's port list.
extern interface bus(input logic a); interface bus(input logic b); endinterface module top; logic x; bus i(x); endmodule
