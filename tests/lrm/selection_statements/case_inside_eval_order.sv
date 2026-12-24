// 12.5.4: case-inside evaluates as a normal case does: the case expression once
// and first, then the items in order. The match is the last item.
module top;
  function automatic int eval(string name, int value);
    $display("eval %s", name);
    return value;
  endfunction

  initial begin
    case (eval("expr", 3)) inside
      eval("a", 1): $display("took a");
      eval("b", 2): $display("took b");
      eval("c", 3): $display("took c");
    endcase
  end
endmodule
