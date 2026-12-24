// 12.4.2: evaluation continues after a true condition is found, for unique and
// unique0. The order is free, so only the set of evaluated conditions is
// printed.
module top;
  int picked;
  logic [2:0] seen;

  function automatic bit cond(int id, bit value);
    seen[id] = 1;
    return value;
  endfunction

  initial begin
    picked = -1;
    seen = '0;
    unique if (cond(0, 1)) picked = 0;
    else if (cond(1, 0))   picked = 1;
    else if (cond(2, 0))   picked = 2;
    $display("unique: picked=%0d seen=%b", picked, seen);

    picked = -1;
    seen = '0;
    unique0 if (cond(0, 1)) picked = 0;
    else if (cond(1, 0))    picked = 1;
    else if (cond(2, 0))    picked = 2;
    $display("unique0: picked=%0d seen=%b", picked, seen);
  end
endmodule
