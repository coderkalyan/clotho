module test;
  typedef union tagged packed { void Invalid; int Valid; } vint_t;
  vint_t v = tagged Invalid;

  function automatic bit probe(int id, bit result);
    $display("evaluated %0d", id);
    return result;
  endfunction

  initial begin
    if (v matches tagged Valid .n &&& probe(1, 1'b1)) $display("first true");
    else $display("first false");
    if (probe(2, 1'b0) &&& probe(3, 1'b1)) $display("second true");
    else $display("second false");
    if (probe(4, 1'b1) &&& v matches tagged Invalid &&& probe(5, 1'b1)) $display("third true");
    else $display("third false");
  end
endmodule
