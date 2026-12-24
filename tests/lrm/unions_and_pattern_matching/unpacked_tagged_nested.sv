module test;
  typedef union tagged {
    struct { bit [4:0] reg1, reg2, regd; } Add;
    union tagged {
      bit [9:0] JmpU;
      struct { bit [1:0] cc; bit [9:0] addr; } JmpC;
    } Jmp;
  } instr_t;
  instr_t i;

  task show;
    case (i) matches
      tagged Add '{.r1, .r2, .rd}                : $display("Add %0d %0d %0d", r1, r2, rd);
      tagged Jmp (tagged JmpU .a)                : $display("JmpU %0d", a);
      tagged Jmp (tagged JmpC '{addr:.a, cc:.c}) : $display("JmpC %0d %0d", c, a);
    endcase
  endtask

  initial begin
    i = tagged Add '{5'd19, 5'd4, 5'd3};
    i.Add.reg2 = 5'd6;
    show;
    i = tagged Jmp (tagged JmpU 10'd239);
    show;
    i = tagged Jmp (tagged JmpC '{2'd2, 10'd83});
    $display("cc %0d", i.Jmp.JmpC.cc);
    show;
  end
endmodule
