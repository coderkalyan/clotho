// A tagged union can have a void member, whose tag is all it holds.
module top;
  typedef union tagged {
    void Invalid;
    int Valid;
  } vint_t;
  vint_t v;
  function automatic void show(vint_t x);
    case (x) matches
      tagged Invalid: $display("invalid");
      tagged Valid .n: $display("valid %0d", n);
    endcase
  endfunction
  initial begin
    v = tagged Valid (23 + 34);
    show(v);
    v = tagged Invalid;
    show(v);
  end
endmodule
