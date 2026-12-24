// 7.8.4: a packed struct index is integral and is ordered as one unsigned vector.
module top;
  typedef struct packed {
    bit [3:0] hi;
    bit [3:0] lo;
  } key_t;
  int a[key_t];
  key_t k;
  initial begin
    a[8'h91] = 1;
    a[8'h12] = 2;
    a[8'h1F] = 3;
    if (a.first(k))
      do $display("%h.%h %0d", k.hi, k.lo, a[k]); while (a.next(k));
  end
endmodule
