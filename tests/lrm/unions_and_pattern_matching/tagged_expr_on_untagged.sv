module test;
  typedef union packed { int i; bit [31:0] b; } num_t;
  num_t n;
  initial begin
    n = tagged i 5;
  end
endmodule
