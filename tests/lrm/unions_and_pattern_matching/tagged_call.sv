module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;

  function automatic vint_t positive(int x);
    if (x < 0) return tagged Invalid;
    return tagged Valid x;
  endfunction

  function automatic void show(vint_t v);
    case (v) matches
      tagged Invalid  : $display("Invalid");
      tagged Valid .n : $display("Valid %0d", n);
    endcase
  endfunction

  initial begin
    show(tagged Valid 4);
    show(tagged Invalid);
    show(positive(6));
    show(positive(-6));
  end
endmodule
