// 12.5: the case expression is evaluated once, before the items, and the items
// in the order written. The match is the last item, so all are evaluated.
module top;
  function automatic int eval(string name, int value);
    $display("eval %s", name);
    return value;
  endfunction

  initial begin
    case (eval("expr", 4))
      eval("a", 1):               $display("took a");
      eval("b", 2), eval("c", 3): $display("took b or c");
      eval("d", 4):               $display("took d");
    endcase
  end
endmodule
