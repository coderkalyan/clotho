// 11.4.12.1: the operand is evaluated exactly once in a string replication as
// well, for any multiplier including zero.
module t;
  int    calls;
  int    n;
  string r;
  function automatic string f();
    calls = calls + 1;
    return "ab";
  endfunction
  initial begin
    calls = 0;
    n = 3;
    r = {n{f()}};
    $display("three [%s] calls=%0d", r, calls);
    calls = 0;
    n = 0;
    r = {n{f()}};
    $display("zero [%s] calls=%0d", r, calls);
  end
endmodule
