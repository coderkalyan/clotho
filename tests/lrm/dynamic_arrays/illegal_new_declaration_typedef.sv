// 7.5.1, 7.4.4: a dimension of the variable comes to the left of those of its type, so e
// is a fixed-size array and its declaration cannot use new[].
module test;
  typedef int da_t[];
  da_t d;
  da_t e[2] = new[3];
  initial $display("%0d", d.size());
endmodule
