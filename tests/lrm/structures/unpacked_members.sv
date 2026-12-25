// 7.2: members are referenced by name and hold their values independently,
// in an anonymous structure and in variables of a named one.
module t;
  struct {
    bit [7:0]  opcode;
    bit [23:0] addr;
  } IR;
  typedef struct {
    bit [7:0]  opcode;
    bit [23:0] addr;
  } instruction;
  instruction one, two;

  initial begin
    IR.opcode = 8'hFF;
    IR.addr = 24'h123456;
    IR.opcode = 8'h01;
    $display("%h %h", IR.opcode, IR.addr);
    one.opcode = 8'h11;
    two.opcode = 8'h22;
    one.addr = 24'hABCDEF;
    $display("%h %h", one.opcode, one.addr);
    $display("%h %h", two.opcode, two.addr);
  end
endmodule
