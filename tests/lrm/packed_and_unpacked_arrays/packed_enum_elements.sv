module top;
  typedef enum logic [1:0] {A, B, C, D} e_t;
  e_t [2:0] pe;
  e_t e;
  initial begin
    pe = 6'b01_10_11;
    e = pe[2];
    $display("%s", e.name());
    e = pe[0];
    $display("%s", e.name());
    pe[0] = A;
    $display("%b", pe);
  end
endmodule
