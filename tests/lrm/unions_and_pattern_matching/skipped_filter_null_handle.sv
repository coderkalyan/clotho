module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  class box;
    int x;
  endclass
  vint_t v;
  box h;

  task show;
    case (v) matches
      tagged Valid .n &&& (h.x == n) : $display("case: equal %0d", n);
      tagged Invalid                 : $display("case: Invalid");
    endcase
    unique case (v) matches
      tagged Valid .n &&& (h.x == n) : $display("unique case: equal %0d", n);
      tagged Invalid                 : $display("unique case: Invalid");
    endcase
  endtask

  initial begin
    v = tagged Invalid;
    show;
    h = new;
    h.x = 5;
    v = tagged Valid 5;
    show;
  end
endmodule
