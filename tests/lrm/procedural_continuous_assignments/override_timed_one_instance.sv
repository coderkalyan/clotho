// LRM 10.6.2, 9.4.5, 23.6: a `force` of a variable of one instance overrides the delayed updates of
// that instance only.
module m(input int k);
  int q = 0;
  initial repeat (3) #2 q <= #1 q + k;
endmodule

module top;
  m u1(1), u2(10);

  initial begin
    #4 force u1.q = 100;
    #2 $display("%0d %0d", u1.q, u2.q);
    release u1.q;
    #2 $display("%0d %0d", u1.q, u2.q);
  end
endmodule
