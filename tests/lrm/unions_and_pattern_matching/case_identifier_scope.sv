module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;
  int n = 99;

  task show;
    case (v) matches
      tagged Valid .n &&& n == 5 : $display("bound %0d", n);
      default                    : $display("outer %0d", n);
    endcase
  endtask

  initial begin
    v = tagged Valid 5;
    show;
    v = tagged Valid 6;
    show;
    $display("after %0d", n);
  end
endmodule
