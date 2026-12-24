// 6.20.7, 20.6.3: the argument of $isunbounded may be a parameter named through an instance.
module leaf #(parameter int P = 5);
endmodule
module top;
  leaf u0();
  leaf #(.P($)) u1();
  initial $display("%b %b", $isunbounded(u0.P), $isunbounded(u1.P));
endmodule
