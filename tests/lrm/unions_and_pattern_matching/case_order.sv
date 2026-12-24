module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;

  task show;
    case (v) matches
      default        : $display("default");
      tagged Valid 5 : $display("five");
      tagged Valid .*: $display("some value");
      tagged Valid 6 : $display("six");
    endcase
  endtask

  initial begin
    v = tagged Valid 5;
    show;
    v = tagged Valid 6;
    show;
    v = tagged Invalid;
    show;
  end
endmodule
