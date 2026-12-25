module test;
  typedef union { int i; byte b; } u_t;
  initial begin
    $display("%0d", $bits(u_t));
  end
endmodule
