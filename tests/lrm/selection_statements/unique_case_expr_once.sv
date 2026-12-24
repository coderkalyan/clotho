// 12.5.3: unique-case evaluates the case expression exactly once and before
// any item, although the items may be evaluated in any order.
module top;
  int calls = 0;
  bit early = 0;

  function automatic int expr();
    calls++;
    return 2;
  endfunction

  function automatic int item(int value);
    if (calls == 0) early = 1;
    return value;
  endfunction

  initial begin
    unique case (expr())
      item(1): $display("one");
      item(2): $display("two");
      item(3): $display("three");
    endcase
    $display("calls=%0d early=%b", calls, early);
  end
endmodule
