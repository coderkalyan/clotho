module test;
  typedef union tagged packed {
    void Nop;
    struct packed { bit [4:0] reg1, reg2, regd; } Add;
  } instr_t;
  instr_t i;

  initial begin
    i = tagged Add '{5'd1, 5'd2, 5'd3};
    i.Add = '{5'd19, 5'd4, 5'd3};
    $display("%0d %0d %0d", i.Add.reg1, i.Add.reg2, i.Add.regd);
    i.Add.reg2 = 5'd6;
    $display("%0d %0d %0d", i.Add.reg1, i.Add.reg2, i.Add.regd);
  end
endmodule
