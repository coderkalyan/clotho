// 9.2.2.2: a process in another module may not assign the variable either.
module sub(input logic a); logic y; always_comb y = a; endmodule module top; logic a; sub u(.a(a)); initial u.y = 1'b1; endmodule
