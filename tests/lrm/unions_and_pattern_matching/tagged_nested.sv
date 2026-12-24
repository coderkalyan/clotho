module test;
  typedef union tagged packed {
    struct packed { bit [4:0] reg1, reg2, regd; } Add;
    union tagged packed {
      bit [9:0] JmpU;
      struct packed { bit [1:0] cc; bit [9:0] addr; } JmpC;
    } Jmp;
  } instr_t;
  instr_t i;

  initial begin
    i = tagged Jmp (tagged JmpU 10'd239);
    $display("JmpU %0d", i.Jmp.JmpU);
    i = tagged Jmp (tagged JmpC '{2'd2, 10'd83});
    $display("JmpC %0d %0d", i.Jmp.JmpC.cc, i.Jmp.JmpC.addr);
    i = tagged Jmp (tagged JmpC '{addr:10'd84, cc:2'd1});
    $display("JmpC %0d %0d", i.Jmp.JmpC.cc, i.Jmp.JmpC.addr);
  end
endmodule
