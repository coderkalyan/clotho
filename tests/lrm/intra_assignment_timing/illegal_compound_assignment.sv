// The syntax of += and its kin has no place for a timing control.
module t;
  int a, b;
  initial a += #5 b;
endmodule
