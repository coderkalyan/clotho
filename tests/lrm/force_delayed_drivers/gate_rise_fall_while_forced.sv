// A gate with separate rise and fall delays has an output change in flight when
// its variable is forced or released. Each change arrives at its own time.
module top;
  logic a, y;
  buf #(3, 7) g(y, a);
  always @(y) $display("%0d y=%b", $time, y);
  initial begin
    a = 0;
    #10 force y = 1;
    #10 a = 1;
    #1  release y;
    #9  a = 0;
    #2  force y = 0;
    #2  release y;
    #6  $finish;
  end
endmodule
