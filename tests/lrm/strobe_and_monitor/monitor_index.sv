// m[i] changes with its index and with the selected element, but not with the other elements.
module top;
  int m [0:2];
  int i;

  initial begin
    $monitor("%0d: %0d", $time, m[i]);
    m[0] = 10;
    m[1] = 11;
    m[2] = 12;
    #10 i = 2;
    #10 m[1] = 50;
    #10 m[2] = 13;
    #10 m[0] = 51;
    #10 $finish;
  end
endmodule
