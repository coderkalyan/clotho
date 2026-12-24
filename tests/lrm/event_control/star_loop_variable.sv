// 9.4.2.2: a loop variable declared inside the statement does not exist while
// the process waits; it neither prevents @* nor runs the statement again.
module top;
  logic [3:0] a = 4'b0000, y = 4'b0000;

  always @* begin
    for (int k = 0; k < 4; k++) y[k] = a[3 - k];
    $display("ran at %0d", $time);
  end

  initial begin
    #1 a = 4'b0001;
    #1 $display("y=%b", y);
  end
endmodule
