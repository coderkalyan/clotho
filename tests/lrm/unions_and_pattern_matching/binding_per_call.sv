module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;

  function automatic int total(vint_t v);
    int rest;
    if (v matches tagged Valid .n &&& n > 0) begin
      rest = total(tagged Valid (n - 1));
      return rest + n;
    end
    return 0;
  endfunction

  initial $display("total %0d", total(tagged Valid 4));
endmodule
