module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v;
  int calls = 0;

  function vint_t fetch();
    calls = calls + 1;
    return tagged Valid calls;
  endfunction

  function bit change();
    v = tagged Valid 9;
    return 1'b0;
  endfunction

  initial begin
    case (fetch()) matches
      tagged Invalid  : $display("call: Invalid");
      tagged Valid 2  : $display("call: two");
      tagged Valid 3  : $display("call: three");
      tagged Valid .n : $display("call: value %0d", n);
    endcase
    $display("calls %0d", calls);
    v = tagged Valid 5;
    case (v) matches
      tagged Valid .n &&& change() : $display("variable: filter true");
      tagged Valid 9               : $display("variable: read again");
      tagged Valid .n              : $display("variable: value %0d", n);
      tagged Invalid               : $display("variable: Invalid");
    endcase
  end
endmodule
