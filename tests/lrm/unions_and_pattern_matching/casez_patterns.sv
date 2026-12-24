module test;
  typedef union tagged packed {
    void Nop;
    bit [1:0] Few;
    struct packed { logic [3:0] op; int arg; } Ins;
  } instr_t;
  instr_t v;

  task show;
    casez (v) matches
      tagged Ins '{4'b1??0, .a} : $display("first %0d", a);
      tagged Ins '{4'b0111, .a} : $display("second %0d", a);
      tagged Few 2'b?1          : $display("Few odd");
      tagged Nop                : $display("Nop");
      default                   : $display("default");
    endcase
  endtask

  initial begin
    v = tagged Ins '{4'b1010, 1};
    show;
    v = tagged Ins '{4'b1x10, 2};
    show;
    v = tagged Ins '{4'bz010, 3};
    show;
    v = tagged Ins '{4'bx010, 4};
    show;
    v = tagged Ins '{4'b0z11, 5};
    show;
    v = tagged Few 2'b01;
    show;
    v = tagged Few 2'b10;
    show;
    v = tagged Nop;
    show;
  end
endmodule
