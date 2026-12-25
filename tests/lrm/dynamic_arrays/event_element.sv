// 9.4.2: an event control on an element of a dynamic array responds to a change of that
// element and not to a change of another one.
module test;
  int d[] = new[2];
  initial begin
    @(d[1]);
    $display("%0d at %0d", d[1], $time);
  end
  initial begin
    #1 d[0] = 5;
    #1 d[1] = 7;
  end
endmodule
