// 23.3.3.5: the elements of an array of strings go to the instances left index to left
// index, whatever their lengths.
module top;
  string s[2] = '{"ab", "cde"};
  show u[1:0](s);
  initial #1 $display("1 0: %s %s", u[1].s, u[0].s);
endmodule

module show(input var string s);
endmodule
