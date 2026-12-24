// 12.4.1: conditions are evaluated in order, and the first true one ends the
// chain, so the third is never evaluated.
module top;
  function automatic bit cond(int id, bit value);
    $display("eval %0d", id);
    return value;
  endfunction

  initial begin
    if (cond(1, 0))      $display("took 1");
    else if (cond(2, 1)) $display("took 2");
    else if (cond(3, 1)) $display("took 3");
    else                 $display("took else");
  end
endmodule
