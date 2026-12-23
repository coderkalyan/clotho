// 12.4.2 with 12.4.1: priority-if evaluates in the listed order and stops at
// the first true condition. A later true condition is no violation.
module top;
  function automatic bit cond(int id, bit value);
    $display("eval %0d", id);
    return value;
  endfunction

  initial begin
    priority if (cond(1, 0)) $display("took 1");
    else if (cond(2, 1))     $display("took 2");
    else if (cond(3, 1))     $display("took 3");
  end
endmodule
