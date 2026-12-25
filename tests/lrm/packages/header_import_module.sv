// 26.4: header imports serve the parameter list, the port list and the body of a module.
package a;
  typedef struct packed {
    logic [7:0] opcode;
    logic [23:0] addr;
  } instruction_t;
endpackage

package b;
  parameter int SIZE = 8;
  typedef enum logic { FALSE, TRUE } boolean_t;
endpackage

module decode
  import a::instruction_t, b::*;
  #(parameter int WIDTH = SIZE)
  (input instruction_t ins, output logic [WIDTH-1:0] op, output boolean_t ok);
  boolean_t seen = TRUE;
  assign op = ins.opcode;
  always_comb ok = boolean_t'(ins.addr == 24'd5);
  initial #1 $display("width %0d, body %s", WIDTH, seen.name());
endmodule

module top;
  a::instruction_t ins = {8'h3c, 24'd5};
  logic [7:0] op;
  b::boolean_t ok;
  decode u(.ins(ins), .op(op), .ok(ok));
  initial #2 $display("op %h, ok %s", op, ok.name());
endmodule
