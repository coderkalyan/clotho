// LRM 9.4.2. The same for a function called in an event control's expression, where the
// function also draws a random number.
module top;
  int a, b, n1;
  (* maybe_unused *) int n2;
  function int z(); return int'($urandom) & 0; endfunction
  function int w(); b = a; return int'($urandom) & 0; endfunction
  always @(b + (a & 0) + z()) n1 = b;
  always @(a + b + w()) n2 = a + b;
  initial begin
    #1 a = 3;
    #1 $display("b=%0d n1=%0d", b, n1);
  end
endmodule
