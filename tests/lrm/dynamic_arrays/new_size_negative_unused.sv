// 7.5.1: a negative size is an error when the statement executes, so a constant one in a
// statement that never executes is accepted (ruling D8). A tool may warn about it.
module test;
  parameter N = 0;
  int d[];
  initial begin
    d = new[2];
    if (N > 0) d = new[N - 1];
    $display("%0d", d.size());
  end
endmodule
