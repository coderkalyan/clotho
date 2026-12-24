// The operands of a replication are evaluated exactly once, whatever the
// multiplier, zero included.
module t;
  string s;
  int n, calls;
  function string next();
    calls = calls + 1;
    return "x";
  endfunction
  initial begin
    n = 3;
    s = {n{next()}};
    $display("[%s] calls=%0d", s, calls);
    n = 0;
    s = {n{next()}};
    $display("[%s] calls=%0d", s, calls);
  end
endmodule
