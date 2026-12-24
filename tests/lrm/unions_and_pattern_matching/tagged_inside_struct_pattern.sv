module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  typedef struct packed { int id; vint_t v; } item_t;
  item_t s;

  task show;
    case (s) matches
      '{.i, tagged Invalid}  : $display("%0d Invalid", i);
      '{1, tagged Valid .n}  : $display("one Valid %0d", n);
      '{.i, tagged Valid .n} : $display("%0d Valid %0d", i, n);
    endcase
  endtask

  initial begin
    s.id = 1;
    s.v = tagged Invalid;
    show;
    s.v = tagged Valid 5;
    show;
    s.id = 2;
    show;
  end
endmodule
