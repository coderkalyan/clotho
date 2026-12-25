module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;

  task show;
    case (v) matches
      (tagged Valid 5) : $display("five");
      tagged Invalid   : $display("Invalid");
      .w               : $display("whole %0d", w.Valid);
    endcase
    case (v) matches
      tagged Valid 6 : $display("six");
      .*             : $display("anything");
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
