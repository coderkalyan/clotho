// 9.4.2.2: variables that appear in a subroutine call are waited for. An output
// argument is no exception: only the left-hand side of an assignment is.
module top;
  int a = 0, y = 0;

  task copy(input int from, output int to);
    to = from;
  endtask

  always @* begin
    copy(a, y);
    $display("ran at %0d", $time);
  end

  initial begin
    #1 a = 4;  // the input argument
    #1 y = 7;  // the output argument
  end
endmodule
