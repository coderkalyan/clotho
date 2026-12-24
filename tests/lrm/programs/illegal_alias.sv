// 24.3 (Syntax 24-1): a net alias is not a program item.
module top;
endmodule

program p;
  wire a, b;
  alias a = b;
  initial #1;
endprogram
