module top;
  typedef struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } pair_t;
  pair_t [1:0] a;
  initial begin
    a = 16'hABCD;
    $display("%h %h %h %h", a[1].hi, a[1].lo, a[0].hi, a[0].lo);
    a[1].lo = 4'h0;
    a[0] = 8'h12;
    $display("%h", a);
  end
endmodule
