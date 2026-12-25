// Assigning a variable the value it already holds is not a change.
module top;
  int a;

  initial begin
    $monitor("%0d: a=%0d", $time, a);
    a = 5;
    #10 a = 5;
    #10 a <= 5;
    #10 a = 6;
    #10 $finish;
  end
endmodule
