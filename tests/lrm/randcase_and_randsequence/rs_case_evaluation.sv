// 18.17.3: the case expression is evaluated once, before the items. All item
// expressions are evaluated in the order given, also those after the match.
module top;
  function int value(int v);
    $display("case expression");
    return v;
  endfunction

  function int item(int v);
    $display("item %0d", v);
    return v;
  endfunction

  initial
    randsequence (main)
      main  : case (value(1)) item(0) : other ; item(1), item(2) : match ; item(3) : other ; endcase ;
      other : { $display("other"); } ;
      match : { $display("match"); } ;
    endsequence
endmodule
