// 27.2: a port declaration in a generate block does not declare the module's port.
module top(a); if (1) begin : g input a; end endmodule
