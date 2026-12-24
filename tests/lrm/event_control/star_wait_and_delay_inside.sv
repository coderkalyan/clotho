// 9.4.2.2: variables that appear only in wait and delay expressions inside the
// statement are not waited for.
module top;
  int b = 0, d = 1, y = 0;
  logic w = 1;

  always @* begin
    wait (w) #(d) y = b;
    $display("ran at %0d", $time);
  end

  initial begin
    #10 w = 0;
    #10 w = 1;
    #10 d = 2;
    #10 b = 1;  // t=40, y is assigned 2 later
  end
endmodule
