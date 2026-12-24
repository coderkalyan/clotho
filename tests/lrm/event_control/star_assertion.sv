// 9.2.2.2.2: @* waits for the expressions of immediate assertions in the
// statement.
module top;
  int e = 0;

  always @* begin
    assert (e < 10);
    $display("ran at %0d", $time);
  end

  initial #1 e = 1;
endmodule
