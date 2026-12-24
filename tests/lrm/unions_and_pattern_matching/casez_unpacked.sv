module test;
  typedef union tagged {
    void Nop;
    struct { logic [3:0] op; int arg; } Ins;
  } instr_t;
  instr_t v;

  task show;
    casez (v) matches
      tagged Ins '{4'b1??0, .a} : $display("match %0d", a);
      tagged Nop                : $display("Nop");
      default                   : $display("default");
    endcase
  endtask

  initial begin
    v = tagged Ins '{4'bz110, 1};
    show;
    v = tagged Ins '{4'b1011, 2};
    show;
    v = tagged Nop;
    show;
  end
endmodule
