// 11.4.13: the left operand is one expression, evaluated once however many members there are.
module top;
  int calls = 0;
  bit r;
  function int next();
    calls++;
    return 7;
  endfunction
  initial begin
    r = next() inside {1, 2, [5:9]};
    $display("left operand: result %b calls %0d", r, calls);
    // Ruling on 11.4.13 with 11.3.5: every member is evaluated, also after a match.
    calls = 0;
    r = 1 inside {1, next()};
    $display("member after a match: result %b calls %0d", r, calls);
  end
endmodule
