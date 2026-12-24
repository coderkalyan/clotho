module test;
  typedef union tagged packed { bit [9:0] Near; bit [9:0] Far; } target_t;
  typedef union tagged packed { void Nop; target_t Jmp; } instr_t;
  instr_t i;

  task show;
    case (i) matches
      tagged Nop                : $display("Nop");
      tagged Jmp tagged Near .a : $display("Near %0d", a);
      tagged Jmp tagged Far .a  : $display("Far %0d", a);
    endcase
  endtask

  initial begin
    i = tagged Jmp (tagged Near 10'd4);
    show;
    i = tagged Jmp (tagged Far 10'd5);
    show;
  end
endmodule
