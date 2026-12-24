// An escaped identifier can be a port, and names it.
module m(\a+b , .\c-d (q));
  input \a+b ;
  output q;
  assign q = ~ \a+b ;
endmodule

module top;
  wire y;
  m u(.\c-d (y), .\a+b (1'b1));
  initial begin
    #1;
    $display("%b", y);
  end
endmodule
