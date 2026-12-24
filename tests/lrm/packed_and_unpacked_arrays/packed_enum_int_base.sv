module top;
  typedef enum {P, Q} i_t;
  i_t [1:0] v;
  initial begin
    v[1] = Q;
    v[0] = P;
    $display("%h", v);
  end
endmodule
