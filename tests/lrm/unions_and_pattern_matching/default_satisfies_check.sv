module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;

  initial begin
    v = tagged Valid 5;
    unique case (v) matches
      tagged Invalid : $display("unique: Invalid");
      default        : $display("unique: default");
    endcase
    priority case (v) matches
      tagged Invalid : $display("priority: Invalid");
      default        : $display("priority: default");
    endcase
    #1 $display("end");
  end
endmodule
