// 9.4.2.2, example 3: a variable that appears only in an event control inside
// the statement is not waited for.
module top;
  int i = 0, b = 0, kid = 0;

  always @* begin
    $display("started at %0d", $time);
    @(i) kid = b;
    $display("finished at %0d", $time);
  end

  initial begin
    #1 i = 1;  // does not start it
    #1 b = 1;
    #1 i = 2;
    #1 i = 3;  // does not start it
    #1 b = 2;
    #1 i = 4;
  end
endmodule
