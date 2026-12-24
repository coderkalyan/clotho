// 11.4.12.1: the operand of a replication is evaluated once, not once per
// copy, and also when the multiplier is zero.
module t;
  int         calls;
  logic [7:0] r;
  function automatic logic [1:0] f();
    calls = calls + 1;
    return 2'b10;
  endfunction
  initial begin
    calls = 0;
    r = {4{f()}};
    $display("four %b calls=%0d", r, calls);
    calls = 0;
    r = {4'h5, {0{f()}}};
    $display("zero %b calls=%0d", r, calls);
  end
endmodule
