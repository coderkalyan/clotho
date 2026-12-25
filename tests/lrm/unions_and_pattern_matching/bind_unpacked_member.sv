module test;
  typedef union tagged {
    struct { bit [4:0] reg1, reg2; } Add;
    union tagged { bit [9:0] JmpU; bit [9:0] JmpC; } Jmp;
  } instr_t;
  instr_t i;

  task show;
    case (i) matches
      tagged Add .s : $display("Add %0d %0d", s.reg1, s.reg2);
      tagged Jmp .j : case (j) matches
                        tagged JmpU .a : $display("JmpU %0d", a);
                        tagged JmpC .a : $display("JmpC %0d", a);
                      endcase
    endcase
  endtask

  initial begin
    i = tagged Add '{5'd7, 5'd8};
    show;
    i = tagged Jmp (tagged JmpC 10'd83);
    show;
  end
endmodule
