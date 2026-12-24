module test;
  typedef union tagged packed {
    void Nop;
    struct packed { bit [4:0] reg1, reg2, regd; } Add;
  } instr_t;
  instr_t i;
  bit e;
  bit [4:0] e1 = 5'd7;
  bit [4:0] e2 = 5'd8;
  bit [4:0] ed = 5'd9;

  initial begin
    e = 1'b1;
    i = ( e ? tagged Add '{ e1, 5'd4, ed }
            : tagged Add '{ reg2:e2, regd:5'd3, reg1:5'd19 });
    $display("%0d %0d %0d", i.Add.reg1, i.Add.reg2, i.Add.regd);
    e = 1'b0;
    i = ( e ? tagged Add '{ e1, 5'd4, ed }
            : tagged Add '{ reg2:e2, regd:5'd3, reg1:5'd19 });
    $display("%0d %0d %0d", i.Add.reg1, i.Add.reg2, i.Add.regd);
  end
endmodule
