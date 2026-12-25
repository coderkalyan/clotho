module test;
  typedef union tagged packed {
    struct packed { bit [4:0] reg1, reg2, regd; } Add;
    union tagged packed {
      bit [9:0] JmpU;
      struct packed { bit [1:0] cc; bit [9:0] addr; } JmpC;
    } Jmp;
  } instr_t;
  instr_t i;

  task show;
    case (i) matches
      tagged Add .s : case (s) matches
                        '{.*, .*, 5'd0} : $display("Add discard %0d", s.reg1);
                        '{.a, .b, .d}   : $display("Add %0d %0d %0d", a, b, d);
                      endcase
      tagged Jmp .j : case (j) matches
                        tagged JmpU .a        : $display("JmpU %0d", a);
                        tagged JmpC '{.c, .a} : $display("JmpC %0d %0d", c, a);
                      endcase
    endcase
  endtask

  initial begin
    i = tagged Add '{5'd7, 5'd8, 5'd0};
    show;
    i = tagged Add '{5'd1, 5'd2, 5'd3};
    show;
    i = tagged Jmp (tagged JmpU 10'd239);
    show;
    i = tagged Jmp (tagged JmpC '{2'd2, 10'd83});
    show;
  end
endmodule
