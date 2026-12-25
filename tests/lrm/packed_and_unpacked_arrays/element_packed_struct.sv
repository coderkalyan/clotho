module top;
  typedef struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } pair_t;
  pair_t a [2];
  initial begin
    a[1] = 8'hAB;
    a[1].lo = 4'hC;
    $display("%h %h", a[1].hi, a[1]);
    $display("%h", a[0]);
  end
endmodule
