module test;
  typedef union tagged { void Invalid; int Valid; } vint_t;
  vint_t a, b;

  task show(string name, vint_t v);
    case (v) matches
      tagged Invalid  : $display("%s Invalid", name);
      tagged Valid .n : $display("%s Valid %0d", name, n);
    endcase
  endtask

  initial begin
    a = tagged Valid 5;
    b = a;
    a = tagged Invalid;
    show("a", a);
    show("b", b);
    b = a;
    show("b", b);
  end
endmodule
