module top;
  typedef byte two_t [2];
  two_t p;
  initial begin
    p = two_t'({4'h6, 4'hf});
    $display("%h %h", p[0], p[1]);
    $finish;
  end
endmodule
