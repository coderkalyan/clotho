module test;
  typedef union tagged packed {
    int Add;
    union tagged packed {
      bit [9:0] JmpU;
      struct packed { bit [1:0] cc; bit [9:0] addr; } JmpC;
    } Jmp;
  } instr_t;
  instr_t e;

  task show;
    if (e matches (tagged Jmp .j) &&&
        j matches (tagged JmpC '{cc:.c, addr:.a}) &&&
        c != 2'd0)
      $display("taken %0d %0d", c, a);
    else
      $display("not taken");
  endtask

  initial begin
    e = tagged Jmp (tagged JmpC '{2'd2, 10'd83});
    show;
    e = tagged Jmp (tagged JmpC '{2'd0, 10'd83});
    show;
    e = tagged Jmp (tagged JmpU 10'd239);
    show;
    e = tagged Add 1;
    show;
  end
endmodule
