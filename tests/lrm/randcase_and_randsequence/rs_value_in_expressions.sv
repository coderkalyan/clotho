// 18.17.7: the variable that holds a returned value is declared within the
// rule, so later arguments and if, case and repeat expressions of the rule can
// read it. Reading it there does not count as an appearance.
module top;
  initial
    randsequence (main)
      main           : v
                       show(v + 1)
                       if (v == 2) if_right else if_wrong
                       case (v) 2 : case_right ; default : case_wrong ; endcase
                       repeat (v) again
                     ;
      int v          : { return 2; } ;
      show (int n)   : { $display("argument: %0d", n); } ;
      if_right       : { $display("if: right"); } ;
      if_wrong       : { $display("if: wrong"); } ;
      case_right     : { $display("case: right"); } ;
      case_wrong     : { $display("case: wrong"); } ;
      again          : { $display("repeat"); } ;
    endsequence
endmodule
