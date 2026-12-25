module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;
  logic [1:0] f;

  task show;
    case (v) matches
      tagged Valid .n &&& (n > 10) : $display("above ten %0d", n);
      tagged Valid .n &&& f        : $display("filter true %0d", n);
      tagged Valid .n              : $display("unfiltered %0d", n);
      tagged Invalid               : $display("Invalid");
    endcase
  endtask

  initial begin
    f = 2'b00;
    v = tagged Valid 20;
    show;
    v = tagged Valid 3;
    show;
    f = 2'b10;
    show;
    f = 2'bxx;
    show;
  end
endmodule
